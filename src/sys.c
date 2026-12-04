#include "game_sys.h"
#include "sys.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <inttypes.h>
#include <errno.h>
#include <unistd.h>
#include <sys/stat.h>
#include <time.h>
#include <limits.h>
#include <stdlib.h>
#include <sys/time.h>
#include "esp_system.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_psram.h"
#include "esp_heap_caps.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "esp_idf_version.h"
#include "esp_app_desc.h"
#include "esp_ota_ops.h"
#include "esp_image_format.h"
#include "esp_log.h"
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_attr.h"

#include "cmd.h"
#include "sd.h"
#include "nv.h"
#include "log.h"
#include "ansi.h"
#include "text.h"
#include "script.h"
#include "ui.h"

#define SYS_WAIT_MAX	60000
#define SYS_REBOOT_MS	300	/* let OK reach the client first */
#define SYS_STAMP_TRIES	100	/* _1 .. _99 suffixes */
#define SYS_CLOCK_SET	1577836800	/* 2020-01-01: below = never set (boots at 1970) */
#define SYS_CLOCK_MAX	4102444800LL	/* 2100-01-01 */
#define SYS_DATA_DIR	SD_MOUNT_POINT "/scripts/data"
#define SYS_SDATA_DIR	SD_MOUNT_POINT "/sys/data"	/* data of /sys/ scripts */
#define SYS_PFX		"/sys/"			/* console: FCAT /sys/name ... */
#define SYS_PFX_LEN	5
#define SYS_NV_DIR	SD_MOUNT_POINT "/sys"	/* name.nvram files */
#define SYS_PATH_MAX	(sizeof(SYS_DATA_DIR) + SYS_FILE_MAX + 8)
#define SYS_FILE_MAX	31	/* FAPP / FCAT ... file name length */
#define SYS_FILE_ERR	"file: name.txt, name.var, name.nvram or /sys/name.txt|var"
#define SYS_LINE_MAX	200	/* FCAT: longer lines are split */
#define SYS_READ_BLOCK	1024	/* FCAT: bytes read per card access */

static int s_boot;		/* this boot's number (NV sys.bootcnt) */

static const char *sysResetReason(void);
static const char *sysCmdInfo(int argc, char *argv[], cmdReply_t reply);
static const char *sysCmdWait(int argc, char *argv[], cmdReply_t reply);
static const char *sysCmdReboot(int argc, char *argv[], cmdReply_t reply);
static void        sysRestart(void *arg);
static const char *sysCmdMem(int argc, char *argv[], cmdReply_t reply);
static const char *sysCmdAnsi(int argc, char *argv[], cmdReply_t reply);
static const char *sysCmdFdir(int argc, char *argv[], cmdReply_t reply);
static const char *sysCmdFstat(int argc, char *argv[], cmdReply_t reply);
static const char *sysCmdFdelete(int argc, char *argv[], cmdReply_t reply);
static const char *sysDataPath(const char *file, char *path, size_t n, bool *nvram);
static void        sysWaitDone(void *arg);
static const char *sysText(const char *args, char *out, size_t n);
static const char *sysCmdPrint(const char *args, cmdReply_t reply);
static const char *sysCmdClock(const char *args, cmdReply_t reply);
static void        sysTimeEvent(int adj);
static const char *sysCmdDebug(const char *args, cmdReply_t reply);
static const char *sysCmdPrintg(const char *args, cmdReply_t reply);
static const char *sysCmdAppend(const char *args, cmdReply_t reply);
static const char *sysCmdLogcat(int argc, char *argv[], cmdReply_t reply);
static const char *sysFileName(const char *s, size_t len, char *out);
static const char *sysLogList(const char *type, cmdReply_t reply);
static void        sysLogLine(const char *line, bool debug, bool redact, cmdReply_t reply);

/* ================= Public API ================= */

/* OUTPUT and FILE commands share static buffers: one of each group at a time. */
static SemaphoreHandle_t s_outLock, s_fileLock;
static void sysOutLock(bool take)	{ take ? xSemaphoreTake(s_outLock, portMAX_DELAY) : xSemaphoreGive(s_outLock); }
static void sysFileLock(bool take)	{ take ? xSemaphoreTake(s_fileLock, portMAX_DELAY) : xSemaphoreGive(s_fileLock); }

esp_err_t sysInit(void)
{
	s_outLock  = xSemaphoreCreateMutex();
	s_fileLock = xSemaphoreCreateMutex();
	if (!s_outLock || !s_fileLock) {
		return ESP_ERR_NO_MEM;
	}
	cmdSetGroupLock(CMD_G_OUTPUT, sysOutLock);
	cmdSetGroupLock(CMD_G_FILE, sysFileLock);
	s_boot = (nvGetInt("sys.bootcnt") + 1) & 0xFFFF;	/* count this boot */
	char        num[8];
	const char *k[] = { "sys.bootcnt" }, *v[] = { num };
	snprintf(num, sizeof(num), "%d", s_boot);
	if (nvSetMany(1, k, v, NULL) != NULL) {
		ESP_LOGW("sys", "sys.bootcnt not stored");
	}

	esp_err_t err = cmdRegister("INFO", CMD_G_SYSTEM, 0, 0, sysCmdInfo, "INFO - hardware and firmware info");
	if (err == ESP_OK) {
		err = cmdRegister("WAIT", CMD_G_SYSTEM, 1, 1, sysCmdWait, "WAIT ms - pause 0..60000 ms (1 ms resolution)");
	}
	if (err == ESP_OK) {
		err = cmdRegisterRaw("PRINT", CMD_G_OUTPUT, sysCmdPrint, "PRINT text - reply text (\\n \\\\ \\# \\$ \\gX, colour \\i.. \\p..)");
	}
	if (err == ESP_OK) {
		err = cmdRegisterRaw("DEBUG", CMD_G_OUTPUT, sysCmdDebug, "DEBUG text - text to the console");
	}
	if (err == ESP_OK) {
		err = cmdRegisterRaw("PRINTG", CMD_G_OUTPUT, sysCmdPrintg, "PRINTG text - reply text, code characters drawn as glyphs");
	}
	if (err == ESP_OK) {
		err = cmdRegisterRaw("FAPP", CMD_G_FILE, sysCmdAppend, "FAPP file text - append text + new line (name.txt|var|nvram, /sys/name.txt|var)");
	}
	if (err == ESP_OK) {
		err = cmdRegister("FCAT", CMD_G_FILE, 1, 4, sysCmdLogcat, "FCAT file [start [count]] [>DEBUG] - show a data file (name.txt|var|nvram, /sys/name.txt|var)");
	}
	if (err == ESP_OK) {
		err = cmdRegister("FDIR", CMD_G_FILE, 0, 1, sysCmdFdir, "FDIR - list data files (ro|rw size name)\n"
		                                                        "FDIR txt|var|nvram - list one kind");
	}
	if (err == ESP_OK) {
		err = cmdRegister("FSTAT", CMD_G_FILE, 1, 1, sysCmdFstat, "FSTAT file - size:ro|rw (name.txt|var|nvram, /sys/name.txt|var)");
	}
	if (err == ESP_OK) {
		err = cmdRegister("FDELETE", CMD_G_FILE, 1, 1, sysCmdFdelete, "FDELETE file - delete a data file (name.txt|var|nvram, /sys/name.txt|var)");
	}
	if (err == ESP_OK) {
		err = cmdRegister("REBOOT", CMD_G_SYSTEM, 0, 0, sysCmdReboot, "REBOOT - restart the device");
	}
	if (err == ESP_OK) {
		err = cmdRegisterRaw("CLOCK", CMD_G_SYSTEM, sysCmdClock,
		                     "CLOCK - ts:.. epoch:.. time:hh;mm;ss set:0|1 date:yyyy-mm-dd (date last)\n"
		                     "CLOCK +format - the same, date in that strftime format (as date +...)\n"
		                     "CLOCK n - set the clock: n = local time, seconds since 1970");
	}
	if (err == ESP_OK) {
		err = cmdRegister("MEM", CMD_G_SYSTEM, 0, 0, sysCmdMem, "MEM - RAM use: internal, PSRAM, task stacks");
	}
	if (err == ESP_OK) {
		err = cmdRegister("ANSI", CMD_G_CONSOLE, 0, 3, sysCmdAnsi,
		                  "ANSI - colour codes per interface\n"
		                  "ANSI PRINT ALL|UART|USB|TELNET|WEB|BLE 0|1 - colour on that UI\n"
		                  "ANSI DEBUG ALL|UART|USB 0|1 - colour on that console port");
	}
	return err;
}

const char *sysClockSet(long long t)
{
	if (t < SYS_CLOCK_SET || t > SYS_CLOCK_MAX) {
		return "bad time";
	}
	time_t         old = time(NULL);
	long long      d   = t - (long long)old;
	struct timeval tv  = { .tv_sec = (time_t)t, .tv_usec = 0 };
	settimeofday(&tv, NULL);
	int adj = old < SYS_CLOCK_SET ? INT_MIN : d > INT_MAX - 1 ? INT_MAX - 1 : d < INT_MIN + 1 ? INT_MIN + 1 : (int)d;
	uiRunMain(sysTimeEvent, adj);			/* <<SYS TIME ...>> from the main task */
	ESP_LOGI("sys", "clock set: %lld (adj %lld)", t, d);
	return NULL;
}

/* <<SYS TIME yyyymmdd_hhmmss adj:+n|new>> (main task) */
static void sysTimeEvent(int adj)
{
	char      stamp[20], text[64], a[16];
	time_t    now = time(NULL);
	struct tm tm;
	gmtime_r(&now, &tm);				/* the clock holds local time */
	strftime(stamp, sizeof(stamp), "%Y%m%d_%H%M%S", &tm);
	if (adj == INT_MIN) {
		snprintf(a, sizeof(a), "new");
	} else if (adj == 0) {
		snprintf(a, sizeof(a), "0");
	} else {
		snprintf(a, sizeof(a), "%+d", adj);
	}
	snprintf(text, sizeof(text), "<<SYS TIME %s adj:%s>>\n", stamp, a);
	uiSend(text);
}

/* CLOCK | CLOCK +format | CLOCK n */
static const char *sysCmdClock(const char *args, cmdReply_t reply)
{
	while (*args == ' ' || *args == '\t') {
		args++;
	}
	if (*args && *args != '+') {
		char     *end;
		long long t = strtoll(args, &end, 10);
		while (*end == ' ' || *end == '\t') {
			end++;
		}
		if (end == args || *end) {
			return "usage: CLOCK [+format | n]";
		}
		return sysClockSet(t);
	}
	const char *fmt = *args == '+' ? args + 1 : "%F";
	static char date[CMD_LINE_MAX + 1], out[CMD_LINE_MAX + 96];	/* SYSTEM: one at a time (main / script / engine) */
	char        ts[24], hms[24];
	long long   epoch;
	time_t      now = time(NULL);
	bool        set = now >= SYS_CLOCK_SET;
	sysTimestamp(ts, sizeof(ts));
	if (set) {
		struct tm tm;
		gmtime_r(&now, &tm);
		epoch = (long long)now;
		snprintf(hms, sizeof(hms), "%02d;%02d;%02d", tm.tm_hour, tm.tm_min, tm.tm_sec);
		if (!*fmt || strftime(date, sizeof(date), fmt, &tm) == 0) {
			date[0] = '\0';			/* empty, or too long */
		}
	} else {					/* not set: uptime (hours may pass 23), boot code */
		uint32_t s = (uint32_t)(esp_timer_get_time() / 1000000);
		epoch = s;
		snprintf(hms, sizeof(hms), "%02" PRIu32 ";%02" PRIu32 ";%02" PRIu32, s / 3600, (s / 60) % 60, s % 60);
		snprintf(date, sizeof(date), "b%04X", (unsigned)s_boot);
	}
	for (char *p = date; *p; p++) {
		if (*p == ':' || *p == '\n' || *p == '\r') {
			*p = *p == ':' ? ';' : ' ';
		}
	}
	snprintf(out, sizeof(out), "ts:%s epoch:%lld time:%s set:%d date:%s\n", ts, epoch, hms, set, date);
	reply(out);
	return NULL;
}

void sysTimestamp(char *out, size_t n)
{
	time_t now = time(NULL);
	if (now >= SYS_CLOCK_SET) {			/* clock set by a browser (POST /time) */
		struct tm t;
		gmtime_r(&now, &t);			/* the browser sent local time */
		snprintf(out, n, "%04d%02d%02d_%02d%02d%02d", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday,
		         t.tm_hour, t.tm_min, t.tm_sec);
		return;
	}
	uint32_t s = (uint32_t)(esp_timer_get_time() / 1000000);
	snprintf(out, n, "b%04X_%02" PRIu32 "%02" PRIu32 "%02" PRIu32,
	         (unsigned)s_boot, s / 3600, (s / 60) % 60, s % 60);
}

const char *sysTimestampFile(const char *dir, const char *ext, char *out, size_t n)
{
	char        base[24], path[160];
	struct stat st;

	sysTimestamp(base, sizeof(base));
	for (int i = 0; i < SYS_STAMP_TRIES; i++) {
		if (i == 0) {
			snprintf(out, n, "%s%s", base, ext);
		} else {
			snprintf(out, n, "%s_%d%s", base, i, ext);
		}
		snprintf(path, sizeof(path), "%s/%s", dir, out);
		if (stat(path, &st) != 0) {
			return NULL;
		}
	}
	return "no free name";
}

/* ================= Internals ================= */

static const char *sysResetReason(void)
{
	switch (esp_reset_reason()) {
	case ESP_RST_POWERON:   return "power-on";
	case ESP_RST_EXT:       return "external pin";
	case ESP_RST_SW:        return "software";
	case ESP_RST_PANIC:     return "panic";
	case ESP_RST_INT_WDT:   return "interrupt watchdog";
	case ESP_RST_TASK_WDT:  return "task watchdog";
	case ESP_RST_WDT:       return "watchdog";
	case ESP_RST_DEEPSLEEP: return "deep sleep";
	case ESP_RST_BROWNOUT:  return "brownout";
	case ESP_RST_SDIO:      return "SDIO";
	case ESP_RST_USB:       return "USB";
	case ESP_RST_JTAG:      return "JTAG";
	default:                return "unknown";
	}
}

/* ================= Commands ================= */

static const char *sysCmdInfo(int argc, char *argv[], cmdReply_t reply)
{
	char text[160];

	esp_chip_info_t chip;
	esp_chip_info(&chip);
	snprintf(text, sizeof(text), "Chip: %s rev %d.%d, %d cores, %d MHz\n",
	         CONFIG_IDF_TARGET, chip.revision / 100, chip.revision % 100, chip.cores,
	         CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ);
	reply(text);

	uint32_t flash = 0;
	esp_flash_get_size(NULL, &flash);
	snprintf(text, sizeof(text), "Flash: %" PRIu32 " MB  PSRAM: %u MB\n",
	         flash / (1024 * 1024), (unsigned)(esp_psram_get_size() / (1024 * 1024)));
	reply(text);

	snprintf(text, sizeof(text), "Free: %u KB internal, %u KB PSRAM\n",
	         (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
	         (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
	reply(text);

	uint8_t wifi[6] = { 0 }, bt[6] = { 0 };
	esp_read_mac(wifi, ESP_MAC_WIFI_SOFTAP);
	esp_read_mac(bt, ESP_MAC_BT);
	snprintf(text, sizeof(text), "MAC: Wi-Fi " MACSTR "  BT " MACSTR "\n", MAC2STR(wifi), MAC2STR(bt));
	reply(text);

	const esp_app_desc_t *app = esp_app_get_description();
	snprintf(text, sizeof(text), "FW: %s %s (%s %s)\n", app->project_name, app->version, app->date, app->time);
	reply(text);

	snprintf(text, sizeof(text), "IDF: %s\n", esp_get_idf_version());
	reply(text);

	const esp_partition_t *part = esp_ota_get_running_partition();
	snprintf(text, sizeof(text), "Partition: %s\n", part ? part->label : "?");
	reply(text);

	if (part) {					/* image size from its header (read at run time) */
		esp_partition_pos_t  pos = { .offset = part->address, .size = part->size };
		esp_image_metadata_t meta;
		if (esp_image_get_metadata(&pos, &meta) == ESP_OK) {
			snprintf(text, sizeof(text), "App: %" PRIu32 " KB of %" PRIu32 " KB (%" PRIu32 " %%)\n",
			         meta.image_len / 1024, part->size / 1024,
			         (uint32_t)((uint64_t)meta.image_len * 100 / part->size));
		} else {
			snprintf(text, sizeof(text), "App: size unknown of %" PRIu32 " KB\n", part->size / 1024);
		}
		reply(text);
	}

	snprintf(text, sizeof(text), "Boot: %d\n", s_boot);
	reply(text);

	snprintf(text, sizeof(text), "Reset: %s\n", sysResetReason());
	reply(text);

	char stamp[24];
	sysTimestamp(stamp, sizeof(stamp));
	snprintf(text, sizeof(text), "Timestamp: %s\n", stamp);
	reply(text);

	time_t now = time(NULL);
	if (now >= SYS_CLOCK_SET) {
		struct tm t;
		gmtime_r(&now, &t);			/* the browser's local time */
		snprintf(text, sizeof(text), "Clock: %04d-%02d-%02d %02d:%02d:%02d\n", t.tm_year + 1900, t.tm_mon + 1,
		         t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
	} else {
		snprintf(text, sizeof(text), "Clock: not set\n");
	}
	reply(text);

	char state[48];
	scriptState(state, sizeof(state));
	snprintf(text, sizeof(text), "Script: %s\n", state);
	reply(text);

	uint32_t s = (uint32_t)(esp_timer_get_time() / 1000000);
	snprintf(text, sizeof(text), "Uptime: %" PRIu32 "d %02" PRIu32 ":%02" PRIu32 ":%02" PRIu32 "\n",
	         s / 86400, (s / 3600) % 24, (s / 60) % 60, s % 60);
	reply(text);

	uint64_t total, free;
	if (sdInfo(&total, &free) == ESP_OK) {
		snprintf(text, sizeof(text), "SD: %.1f GB, %.1f GB free\n",
		         total / 1073741824.0, free / 1073741824.0);
	} else {
		snprintf(text, sizeof(text), "SD: none\n");
	}
	reply(text);
	return NULL;
}

/* High-resolution wait: a one-shot esp_timer (us) instead of the 5 ms tick.
 * Each call has its own timer and semaphore, so waits from several clients
 * do not interfere. */
static const char *sysCmdWait(int argc, char *argv[], cmdReply_t reply)
{
	int ms;
	if (!cmdParseInt(argv[0], 0, SYS_WAIT_MAX, &ms)) {
		return "ms must be 0..60000";
	}
	if (ms == 0) {
		return NULL;
	}
	SemaphoreHandle_t  done  = xSemaphoreCreateBinary();
	esp_timer_handle_t timer = NULL;
	if (done) {
		esp_timer_create_args_t a = { .callback = sysWaitDone, .arg = done, .name = "wait" };
		if (esp_timer_create(&a, &timer) != ESP_OK) {
			timer = NULL;
		}
	}
	if (!timer) {
		if (done) {
			vSemaphoreDelete(done);
		}
		return "out of memory";
	}
	esp_timer_start_once(timer, (uint64_t)ms * 1000);
	xSemaphoreTake(done, portMAX_DELAY);
	esp_timer_delete(timer);
	vSemaphoreDelete(done);
	return NULL;
}

static void sysWaitDone(void *arg)
{
	xSemaphoreGive((SemaphoreHandle_t)arg);
}

/* Text argument: quotes (textUnquote) then escapes (textUnescape). */
static const char *sysText(const char *args, char *out, size_t n)
{
	const char *err = textUnquote(args, out, n);
	if (!err) {
		err = textUnescape(out, out, n);
	}
	return err;
}

/* PRINT / DEBUG text with colour codes: each line closed (ansiFrame; no
 * INK / PAPER on the console). */
#define SYS_TEXT_MAX	(CMD_LINE_MAX * 4)
static const char *sysCmdPrint(const char *args, cmdReply_t reply)
{
	static EXT_RAM_BSS_ATTR char text[SYS_TEXT_MAX + 2], out[SYS_TEXT_MAX * 2];
	const char *err = sysText(args, text, sizeof(text) - 1);
	if (err) {
		return err;
	}
	strcat(text, "\n");
	ansiFrame(text, ANSI_NONE, ANSI_NONE, out, sizeof(out));
	reply(out);
	return NULL;
}

/* PRINTG text: code characters -> glyph markers (the UI draws them). */
static const char *sysCmdPrintg(const char *args, cmdReply_t reply)
{
	static EXT_RAM_BSS_ATTR char text[SYS_TEXT_MAX + 2], g[SYS_TEXT_MAX * 4 + 2], out[SYS_TEXT_MAX * 6];
	const char *err = textUnquote(args, text, sizeof(text) - 1);
	if (!err) {
		err = ansiPrintg(text, g, sizeof(g) - 1, true);
	}
	if (err) {
		return err;
	}
	strcat(g, "\n");
	ansiFrame(g, ANSI_NONE, ANSI_NONE, out, sizeof(out));
	reply(out);
	return NULL;
}

static const char *sysCmdDebug(const char *args, cmdReply_t reply)
{
	static EXT_RAM_BSS_ATTR char text[SYS_TEXT_MAX + 1], out[SYS_TEXT_MAX * 2];
	const char *err = sysText(args, text, sizeof(text));
	if (err) {
		return err;
	}
	ansiFrame(text, ANSI_NONE, ANSI_NONE, out, sizeof(out));
	dbgf("%s", out);
	return NULL;
}

/* FAPP file text: text + "\n" appended to file (names as FCAT: name.txt,
 * name.var, /sys/name.txt|var, name.nvram; sysDataPath), folders and file
 * created when missing; a read-only file is refused. */
static const char *sysCmdAppend(const char *args, cmdReply_t reply)
{
	static EXT_RAM_BSS_ATTR char text[SYS_TEXT_MAX + 1];
	char        file[SYS_FILE_MAX + 16];
	char        path[SYS_PATH_MAX];
	size_t      len = 0;

	while (*args == ' ' || *args == '\t') {
		args++;
	}
	while (args[len] && args[len] != ' ' && args[len] != '\t') {
		len++;
	}
	if (len == 0) {
		return "usage: FAPP file text";
	}
	if (len >= sizeof(file)) {
		return SYS_FILE_ERR;
	}
	memcpy(file, args, len);
	file[len] = '\0';
	const char *err = sysDataPath(file, path, sizeof(path), NULL);
	if (err) {
		return err;
	}
	args += len;
	err = sysText(*args ? args + 1 : args, text, sizeof(text));
	if (err) {
		return err;
	}
	ansiStrip(text);				/* files never get colour codes */
	ansiGlyphPlain(text);				/* nor glyphs: ASCII */

	sdLock();
	if (sdEnsureMounted() != ESP_OK) {
		sdUnlock();
		return "no SD card";
	}
	err = "write failed";
	bool dirs = true;			/* create the folders on the way: /sys, /scripts/data ... */
	for (char *p = path + strlen(SD_MOUNT_POINT) + 1; dirs && (p = strchr(p, '/')) != NULL; p++) {
		*p   = '\0';
		dirs = mkdir(path, 0775) == 0 || errno == EEXIST;
		*p   = '/';
	}
	struct stat ws;
	if (!dirs) {
		/* write failed */
	} else if (stat(path, &ws) == 0 && !(ws.st_mode & S_IWUSR)) {
		err = "read-only";
	} else {
		FILE *f = fopen(path, "a");
		if (f) {
			bool ok = (fprintf(f, "%s\n", text) >= 0);
			if (fclose(f) == 0 && ok) {
				err = NULL;
			}
		}
	}
	sdUnlock();
	return err;
}

/* File name of len chars: letters, digits, '_' (max 31) -> out (NUL added). */
static const char *sysFileName(const char *s, size_t len, char *out)
{
	for (size_t i = 0; i < len; i++) {
		char c = s[i];
		if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) {
			return "file: letters, digits, '_' only";
		}
	}
	if (len > SYS_FILE_MAX) {
		return "file: max 31 characters";
	}
	memcpy(out, s, len);
	out[len] = '\0';
	return NULL;
}

/* FCAT file [start [count]] [>DEBUG]: show file (name.txt, name.var, name.nvram, /sys/name.txt|var)
 * line by line (or count lines from line start), to the client or the log.
 * In a .nvram file a line starting with '!' shows as "!key=[redacted]".
 * The card is read in
 * blocks and released between them, so sending (which may wait on the
 * network) never holds the SD lock. */
static const char *sysCmdLogcat(int argc, char *argv[], cmdReply_t reply)
{
	static EXT_RAM_BSS_ATTR char blk[SYS_READ_BLOCK];
	char        path[SYS_PATH_MAX];
	char        line[SYS_LINE_MAX + 1];
	size_t      ll     = 0;
	long        pos    = 0;
	bool        debug  = false;
	bool        nvram  = false;
	bool        piece  = false;	/* the line goes on after a SYS_LINE_MAX piece */
	bool        secret = false;	/* .nvram line starting with '!' */
	struct stat st;
	long        from = 1, count = -1, lineNo = 1;	/* lines to show (count -1 = all) */

	int nums = 0;
	for (int i = 1; i < argc; i++) {
		char *e;
		long  v;
		if (strcasecmp(argv[i], ">DEBUG") == 0 && i == argc - 1) {
			debug = true;
		} else if (i == nums + 1 && nums < 2 && (v = strtol(argv[i], &e, 10)) >= (nums ? 0 : 1) &&
		           e != argv[i] && *e == '\0') {
			if (nums++ == 0) {
				from = v;			/* start */
			} else {
				count = v;			/* count */
			}
		} else {
			return "usage: FCAT file [start [count]] [>DEBUG]";
		}
	}
	const char *err = sysDataPath(argv[0], path, sizeof(path), &nvram);
	if (err) {
		return err;
	}

	for (;;) {
		size_t n = 0;
		sdLock();
		if (sdEnsureMounted() != ESP_OK) {
			sdUnlock();
			return pos ? "read failed" : "no SD card";
		}
		if (pos == 0 && (stat(path, &st) != 0 || !S_ISREG(st.st_mode))) {
			sdUnlock();
			return "no such file";
		}
		FILE *f = fopen(path, "rb");
		if (f) {
			if (fseek(f, pos, SEEK_SET) == 0) {
				n = fread(blk, 1, sizeof(blk), f);
			}
			err = ferror(f) ? "read failed" : NULL;
			fclose(f);
		} else {
			err = "read failed";
		}
		sdUnlock();
		if (err) {
			return err;
		}
		if (n == 0) {
			break;
		}
		pos += n;
		for (size_t i = 0; i < n; i++) {
			char c = blk[i];
			if (c == '\r') {
				continue;			/* CR LF files from a PC */
			}
			bool show = lineNo >= from && (count < 0 || lineNo < from + count);
			if (c == '\n') {
				line[ll] = '\0';
				if (show && !(piece && secret)) {
					sysLogLine(line, debug, secret, reply);
				}
				ll     = 0;
				piece  = false;
				secret = false;
				lineNo++;
				continue;
			}
			if (ll == 0 && !piece) {
				secret = nvram && c == '!';
			}
			line[ll++] = ((c >= ' ' && c <= '~') || c == '\t') ? c : '?';	/* ASCII only */
			if (ll == SYS_LINE_MAX) {
				line[ll] = '\0';
				if (show && !(piece && secret)) {
					sysLogLine(line, debug, secret, reply);	/* long line: in pieces */
				}
				ll    = 0;
				piece = true;
			}
		}
		if (count >= 0 && lineNo >= from + count) {
			return NULL;				/* past the range: stop reading */
		}
	}
	if (ll > 0 && lineNo >= from && (count < 0 || lineNo < from + count) && !(piece && secret)) {
		line[ll] = '\0';			/* last line without a line end */
		sysLogLine(line, debug, secret, reply);
	}
	return NULL;
}

/* redact: "!key=value" -> "!key=[redacted]" (no '=' : "![redacted]") */
static void sysLogLine(const char *line, bool debug, bool redact, cmdReply_t reply)
{
	char red[SYS_LINE_MAX + 12];
	if (redact) {
		const char *eq = strchr(line, '=');
		int         kl = eq ? (int)(eq - line) + 1 : 1;
		snprintf(red, sizeof(red), "%.*s[redacted]", kl, line);
		line = red;
	}
	if (debug) {
		dbgf("%s", line);
	} else {
		char out[SYS_LINE_MAX + 14];
		snprintf(out, sizeof(out), "%s\n", line);
		reply(out);
	}
}

/* Size in 5 chars: bytes up to 999, else ii.f / iii + K M G (1024s). */
static void sysSize5(long sz, char out[8])
{
	static const char mag[] = "KMG";
	if (sz < 1000) {
		snprintf(out, 8, "%5ld", sz < 0 ? 0 : sz);
		return;
	}
	double v = (double)sz;
	int    m = -1;
	do {
		v /= 1024.0;
		m++;
	} while (v >= 999.5 && m < 2);
	if (v < 99.95) {
		snprintf(out, 8, "%4.1f%c", v, mag[m]);
	} else {
		snprintf(out, 8, "%4.0f%c", v, mag[m]);
	}
}

void sysListEntry(const char *attr, long size, const char *name, cmdReply_t reply)
{
	bool col = !scriptIsCaller();
	char sz[8], out[160];
	sysSize5(size, sz);
	snprintf(out, sizeof(out), "%s%s %s%s %s%s%s\n", col ? "\x1b[95m" : "", attr, col ? "\x1b[94m" : "", sz,
	         col ? "\x1b[92m" : "", name, col ? "\x1b[39m\x1b[49m" : "");
	reply(out);
}

const char *sysListDir(const char *dir, const char *ext, const char *prefix, bool keepExt,
                       cmdReply_t reply, int *count)
{
	sdEntry_t *e = NULL;
	sdLock();
	int n = (sdEnsureMounted() == ESP_OK) ? sdListAll(dir, ext, &e) : -1;
	sdUnlock();
	if (n == -1) {
		return "no SD card";
	}
	if (n == -2) {
		return "out of memory";
	}
	/* "rw  1.2K name": ro red / rw green, size blue, name green (names in
	 * column 10); no colour codes for a script (GET $v = FDIR) */
	bool col = !scriptIsCaller();
	char sz[8], out[SD_NAME_MAX + 64];
	for (int i = 0; i < n; i++) {
		if (!keepExt) {
			e[i].name[strlen(e[i].name) - strlen(ext)] = '\0';
		}
		sysSize5(e[i].size, sz);
		snprintf(out, sizeof(out), "%s%s %s%s %s%s%s%s\n",
		         col ? (e[i].ro ? "\x1b[91m" : "\x1b[92m") : "", e[i].ro ? "ro" : "rw",
		         col ? "\x1b[94m" : "", sz, col ? "\x1b[92m" : "", prefix, e[i].name,
		         col ? "\x1b[39m\x1b[49m" : "");
		reply(out);
	}
	free(e);
	*count += n;
	return NULL;
}

void sysListCount(int n, cmdReply_t reply)
{
	char out[24];
	snprintf(out, sizeof(out), "%d file%s\n", n, n == 1 ? "" : "s");
	reply(out);
}

/* FDIR [txt|var|nvram|*] (default *): "ro|rw size name" per file, then the count. txt /
 * var: SD:/scripts/data, then SD:/sys/data as /sys/name; nvram: SD:/sys;
 * * = all. Full names (name.txt, /sys/name.var, name.nvram), as FCAT /
 * FSTAT / FDELETE take them. No limit. */
static const char *sysLogList(const char *type, cmdReply_t reply)
{
	static const struct { const char *type, *dir, *ext, *prefix; } kinds[] = {
		{ "txt", SYS_DATA_DIR, ".txt", "" },     { "txt", SYS_SDATA_DIR, ".txt", SYS_PFX },	/* names as FCAT takes them */
		{ "var", SYS_DATA_DIR, ".var", "" },     { "var", SYS_SDATA_DIR, ".var", SYS_PFX },
		{ "nvram", SYS_NV_DIR, ".nvram", "" },
	};
	bool all   = strcmp(type, "*") == 0;
	bool found = all;
	int  n     = 0;
	for (size_t k = 0; k < sizeof(kinds) / sizeof(kinds[0]); k++) {
		found |= strcasecmp(type, kinds[k].type) == 0;
	}
	if (!found) {
		return "usage: FDIR [txt|var|nvram|*]";
	}
	for (size_t k = 0; k < sizeof(kinds) / sizeof(kinds[0]); k++) {
		if (!all && strcasecmp(type, kinds[k].type) != 0) {
			continue;
		}
		const char *err = sysListDir(kinds[k].dir, kinds[k].ext, kinds[k].prefix, true, reply, &n);
		if (err) {
			return err;
		}
	}
	sysListCount(n, reply);
	return NULL;
}

/* ANSI: the colour switches (NV <if>.ansi.ui for PRINT, <if>.ansi.con for
 * DEBUG on the log ports), one line: print.uart:1 ... debug.usb:1.
 * ANSI PRINT|DEBUG ALL|<if> 0|1 stores (NV) and applies at once. */
static const struct { const char *ifc, *key; bool dbg; } s_ansi[] = {
	{ "uart", "uart.ansi.ui", false },     { "usb", "usb.ansi.ui", false },
	{ "telnet", "telnet.ansi.ui", false }, { "web", "web.ansi.ui", false },
	{ "ble", "ble.ansi.ui", false },
	{ "uart", "uart.ansi.con", true },     { "usb", "usb.ansi.con", true },
};
#define SYS_ANSI_N	(int)(sizeof(s_ansi) / sizeof(s_ansi[0]))

static void sysAnsiShow(int which, cmdReply_t reply)	/* which: -1 all, 0 PRINT, 1 DEBUG */
{
	char line[200];
	int  o = 0;
	for (int i = 0; i < SYS_ANSI_N; i++) {
		if (which < 0 || which == (int)s_ansi[i].dbg) {
			o += snprintf(line + o, sizeof(line) - o, "%s%s.%s:%d", o ? " " : "",
			              s_ansi[i].dbg ? "debug" : "print", s_ansi[i].ifc, nvGetInt(s_ansi[i].key));
		}
	}
	snprintf(line + o, sizeof(line) - o, "\n");
	reply(line);
}

static const char *sysCmdAnsi(int argc, char *argv[], cmdReply_t reply)
{
	static const char usage[] = "usage: ANSI [PRINT [ALL|UART|USB|TELNET|WEB|BLE 0|1] | DEBUG [ALL|UART|USB 0|1]]";
	if (argc == 0) {
		sysAnsiShow(-1, reply);
		return NULL;
	}
	int dbg = strcasecmp(argv[0], "DEBUG") == 0 ? 1 : strcasecmp(argv[0], "PRINT") == 0 ? 0 : -1;
	if (dbg < 0 || argc == 2) {
		return usage;
	}
	if (argc == 1) {
		sysAnsiShow(dbg, reply);
		return NULL;
	}
	if ((strcmp(argv[2], "0") != 0 && strcmp(argv[2], "1") != 0)) {
		return usage;
	}
	const char *keys[SYS_ANSI_N], *vals[SYS_ANSI_N];
	int         n   = 0;
	bool        all = strcasecmp(argv[1], "ALL") == 0;
	for (int i = 0; i < SYS_ANSI_N; i++) {
		if (s_ansi[i].dbg == dbg && (all || strcasecmp(argv[1], s_ansi[i].ifc) == 0)) {
			keys[n]   = s_ansi[i].key;
			vals[n++] = argv[2];
		}
	}
	if (n == 0) {
		return dbg ? "usage: ANSI DEBUG ALL|UART|USB 0|1" : "usage: ANSI PRINT ALL|UART|USB|TELNET|WEB|BLE 0|1";
	}
	const char *err = nvSetMany(n, keys, vals, NULL);
	if (err) {
		return err;
	}
	sysAnsiShow(-1, reply);
	return NULL;
}

/* MEM: heap per memory type, then each task's stack: lowest free so far. */
static const char *sysCmdMem(int argc, char *argv[], cmdReply_t reply)
{
	char text[96];
	const struct { const char *name; uint32_t caps; } m[] = {
		{ "Internal", MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT },
		{ "PSRAM", MALLOC_CAP_SPIRAM },
	};
	for (int i = 0; i < 2; i++) {
		snprintf(text, sizeof(text), "%s: free %u KB, lowest %u KB, largest block %u KB\n", m[i].name,
		         (unsigned)(heap_caps_get_free_size(m[i].caps) / 1024),
		         (unsigned)(heap_caps_get_minimum_free_size(m[i].caps) / 1024),
		         (unsigned)(heap_caps_get_largest_free_block(m[i].caps) / 1024));
		reply(text);
	}
#if CONFIG_FREERTOS_USE_TRACE_FACILITY
	UBaseType_t   n  = uxTaskGetNumberOfTasks();
	TaskStatus_t *ts = heap_caps_malloc(n * sizeof(TaskStatus_t), MALLOC_CAP_SPIRAM);
	if (!ts) {
		return "out of memory";
	}
	n = uxTaskGetSystemState(ts, n, NULL);
	reply("Task             prio  stack free (lowest)\n");
	for (UBaseType_t i = 0; i < n; i++) {
		snprintf(text, sizeof(text), "%-16s %4u  %6u B\n", ts[i].pcTaskName, (unsigned)ts[i].uxCurrentPriority,
		         (unsigned)ts[i].usStackHighWaterMark);
		reply(text);
	}
	free(ts);
#else
	reply("(task list needs CONFIG_FREERTOS_USE_TRACE_FACILITY)\n");
#endif
	return NULL;
}

static const char *sysCmdFdir(int argc, char *argv[], cmdReply_t reply)
{
	return sysLogList(argc ? argv[0] : "*", reply);
}

/* FAPP / FCAT / FSTAT / FDELETE file names, always with the extension:
 *   name.txt, name.var        <data>: the home data/ folder (SD:/scripts/data;
 *                             in a /sys/ script SD:/sys/data)
 *   /sys/name.txt|var         SD:/sys/data (console only: scripts take no folder)
 *   name.nvram                SD:/sys/name.nvram (*nvram set; console and
 *                             /sys/ scripts only)
 * name: letters, digits, '_', max 31. */
static const char *sysDataPath(const char *file, char *path, size_t n, bool *nvram)
{
	char        name[SYS_FILE_MAX + 1];
	const char *dir = scriptDataDir(NULL);
	bool        nv  = false, pfx = false;

	bool        script = scriptIsCaller(), sysHome;
	scriptDataDir(&sysHome);
	if (strncasecmp(file, SYS_PFX, SYS_PFX_LEN) == 0) {
		if (script) {
			return "file: no folder in a script (its home data/ folder is used)";
		}
		file += SYS_PFX_LEN;
		dir = SYS_SDATA_DIR;
		pfx = true;
	}
	const char *dot = strchr(file, '.');
	const char *ext = dot ? dot : "";
	if (dot == file) {
		return SYS_FILE_ERR;			/* no name */
	}

	if (strcasecmp(ext, ".nvram") == 0 && !pfx) {
		if (script && !sysHome) {
			return "file: .nvram files only from /sys/ scripts";
		}
		dir = SYS_NV_DIR;
		ext = ".nvram";
		nv  = true;
	} else if (strcasecmp(ext, ".var") == 0) {
		ext = ".var";
	} else if (strcasecmp(ext, ".txt") == 0) {
		ext = ".txt";
	} else {
		return SYS_FILE_ERR;
	}
	const char *err = sysFileName(file, (size_t)(dot - file), name);
	if (!err) {
		snprintf(path, n, "%s/%s%s", dir, name, ext);
	}
	if (nvram) {
		*nvram = nv;
	}
	return err;
}

static const char *sysCmdFstat(int argc, char *argv[], cmdReply_t reply)
{
	char        path[SYS_PATH_MAX];
	struct stat st;
	const char *err = sysDataPath(argv[0], path, sizeof(path), NULL);
	if (err) {
		return err;
	}
	sdLock();
	if (sdEnsureMounted() != ESP_OK) {
		sdUnlock();
		return "no SD card";
	}
	bool ok = stat(path, &st) == 0 && S_ISREG(st.st_mode);
	sdUnlock();
	if (!ok) {
		return "no such file";
	}
	char text[32];
	snprintf(text, sizeof(text), "%ld:%s\n", (long)st.st_size, (st.st_mode & S_IWUSR) ? "rw" : "ro");
	reply(text);
	return NULL;
}

static const char *sysCmdFdelete(int argc, char *argv[], cmdReply_t reply)
{
	char        path[SYS_PATH_MAX];
	struct stat st;
	const char *err = sysDataPath(argv[0], path, sizeof(path), NULL);
	if (err) {
		return err;
	}
	sdLock();
	if (sdEnsureMounted() != ESP_OK) {
		err = "no SD card";
	} else if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
		err = "no such file";
	} else if (!(st.st_mode & S_IWUSR)) {
		err = "read-only";
	} else if (unlink(path) != 0) {
		err = "delete failed";
	}
	sdUnlock();
	return err;
}

bool sysRebootLater(void)
{
	static esp_timer_handle_t timer;
	if (!timer) {
		esp_timer_create_args_t a = { .callback = sysRestart, .name = "reboot" };
		if (esp_timer_create(&a, &timer) != ESP_OK) {
			return false;
		}
	}
	esp_timer_start_once(timer, SYS_REBOOT_MS * 1000);	/* after the reply has gone out */
	return true;
}

static const char *sysCmdReboot(int argc, char *argv[], cmdReply_t reply)
{
	if (gameActive() && !gameIsCaller()) {
		gameEnd(GAME_STOP_REBOOT);			/* the engine saves first (grace) */
	}
	return sysRebootLater() ? NULL : "reboot failed";
}

static void sysRestart(void *arg)
{
	esp_restart();
}
