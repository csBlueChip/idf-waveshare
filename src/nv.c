#include "nv.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include "esp_log.h"
#include "esp_attr.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"

#include "cmd.h"
#include "sd.h"
#include "sys.h"
#include "glyph.h"

static const char *TAG = "nv";

#define NV_NAMESPACE	"wavedemo"
#define NV_VAL_MAX	64		/* incl. NUL */
#define NV_DIR		SD_MOUNT_POINT "/sys"
#define NV_EXT		".nvram"
#define NV_FILE_LINE	160
#define NV_FILE_PAIRS	64
#define NV_CMD_ARGS	12		/* NV SET btn.gpio + 10 GPIOs */

/* Checker: validate 'in' against the key's limits, write the normalised value to out. */
typedef const char *(*nvCheck_t)(const char *in, int min, int max, char *out);

typedef struct {
	const char *key;
	const char *def;
	nvCheck_t   check;
	int         min, max;
	uint8_t     flags;	/* NV_RO, NV_SECRET */
} nvKey_t;

#define NV_RO		1	/* firmware-owned: no NV SET / RESET key; IMPORT skips it; kept by NV RESET */
#define NV_SECRET	2	/* EXPORT writes "!key=value" (FCAT shows [redacted]) */
#define NV_GEN		4	/* default made per board by nvDefault() (def = a description) */

static const char *nvChkText(const char *in, int min, int max, char *out);
static const char *nvChkInt(const char *in, int min, int max, char *out);
static const char *nvChkIp(const char *in, int min, int max, char *out);
static const char *nvChkMask(const char *in, int min, int max, char *out);
static const char *nvChkPwr(const char *in, int min, int max, char *out);
static const char *nvChkUi(const char *in, int min, int max, char *out);
static const char *nvChkRatio(const char *in, int min, int max, char *out);
static const char *nvChkRgb(const char *in, int min, int max, char *out);
static const char *nvChkDbl(const char *in, int min, int max, char *out);
static const char *nvChkTenth(const char *in, int min, int max, char *out);
static const char *nvChkBaud(const char *in, int min, int max, char *out);
static const char *nvChkBlePwr(const char *in, int min, int max, char *out);
static const char *nvChkPin(const char *in, int min, int max, char *out);
static const char *nvChkBtnGpio(const char *in, int min, int max, char *out);
static const char *nvChkGcal(const char *in, int min, int max, char *out);
static bool        nvPinOk(int g);
static const char *nvCrossIp(char (*vals)[NV_VAL_MAX]);
static const char *nvCrossPins(char (*vals)[NV_VAL_MAX]);
static const char *nvChkGfx(const char *in, int min, int max, char *out);
static const char *nvCrossBl(char (*vals)[NV_VAL_MAX]);

static const nvKey_t s_keys[] = {
	/* key               default          check       min  max    flags */
	{ "wifi.ssid",        "CS_wave_xx-yy-zz", nvChkText, 1, 32,    NV_GEN },
	{ "wifi.pwd",         "ChangeMe_xxxx", nvChkText,  8,   63,    NV_SECRET | NV_GEN },
	{ "wifi.ip",          "192.168.4.1",   nvChkIp,    0,   0,     0 },
	{ "wifi.cidr",        "/24",           nvChkMask,  8,   30,    0 },
	{ "wifi.pwr",         "8.5",           nvChkPwr,   2,   20,    0 },
	{ "wifi.gw",          "1",             nvChkInt,   0,   1,     0 },
	{ "wifi.maxconn",     "1",             nvChkInt,   1,   4,     0 },
	{ "ble.name",         "CS_wave_xx-yy-zz", nvChkText, 1, 29,    NV_GEN },
	{ "ble.pwr",          "9",             nvChkBlePwr, -24, 20,   0 },
	{ "sys.ui",           "BLE",          nvChkUi,    0,   0,     0 },
	{ "uart.baud",        "115200",        nvChkBaud,  0,   0,     0 },
	{ "uart.tx",          "43",            nvChkPin,   0,   0,     0 },
	{ "uart.rx",          "44",            nvChkPin,   0,   0,     0 },
	{ "ser.echo",         "1",             nvChkInt,   0,   1,     0 },
	{ "uart.ansi.ui",     "1",             nvChkInt,   0,   1,     0 },
	{ "usb.ansi.ui",      "1",             nvChkInt,   0,   1,     0 },
	{ "telnet.ansi.ui",   "1",             nvChkInt,   0,   1,     0 },
	{ "web.ansi.ui",      "1",             nvChkInt,   0,   1,     0 },
	{ "ble.ansi.ui",      "0",             nvChkInt,   0,   1,     0 },
	{ "uart.ansi.con",    "1",             nvChkInt,   0,   1,     0 },
	{ "usb.ansi.con",     "1",             nvChkInt,   0,   1,     0 },
	{ "uart.gfx.ui",      "ascii",         nvChkGfx,   0,   0,     0 },
	{ "usb.gfx.ui",       "ascii",         nvChkGfx,   0,   0,     0 },
	{ "telnet.gfx.ui",    "ascii",         nvChkGfx,   0,   0,     0 },
	{ "ble.gfx.ui",       "ascii",         nvChkGfx,   0,   0,     0 },
	{ "web.name",         "",              nvChkText,  0,   32,    0 },
	{ "game.devpwd",      "",              nvChkText,  0,   31,    NV_SECRET },
	{ "web.port",         "80",            nvChkInt,   1,   65535, 0 },
	{ "web.captive",      "1",             nvChkInt,   0,   1,     0 },
	{ "telnet.port",      "23",            nvChkInt,   1,   65535, 0 },
	{ "scr.bl",           "20",            nvChkInt,   0,   100,   0 },	/* <= scr.bl.steps (nvCrossBl) */
	{ "scr.bl.steps",     "20",            nvChkInt,   2,   100,   0 },
	{ "btn.deb",          "30",            nvChkInt,   0,   200,   0 },
	{ "btn.long",         "600",           nvChkInt,   50,  5000,  0 },
	{ "btn.dbl",          "300",           nvChkInt,   50,  5000,  0 },
	{ "btn.rpt",          "0",             nvChkInt,   0,   5000,  0 },
	{ "btn.touch",        "0.015",         nvChkRatio, 0,   0,     0 },
	{ "btn.gpio",         "0 2 4 5 6 7 8 9 10 11", nvChkBtnGpio, 1, 10, 0 },
	{ "web.hist",         "50",            nvChkInt,   10,  500,   0 },
	{ "disk.read",        "0,255,0",       nvChkRgb,   0,   255,   0 },
	{ "disk.write",       "255,0,0",       nvChkRgb,   0,   255,   0 },
	{ "imu.arange",       "4",             nvChkDbl,   2,   16,    0 },
	{ "imu.arate",        "224",           nvChkDbl,   28,  896,   0 },
	{ "imu.grange",       "512",           nvChkDbl,   16,  2048,  0 },
	{ "imu.grate",        "224",           nvChkDbl,   28,  896,   0 },
	{ "imu.wom",          "100",           nvChkInt,   1,   255,   0 },
	{ "imu.tap.thr",      "1.3",           nvChkTenth, 1,   79,    0 },
	{ "imu.tap.gap",      "500",           nvChkInt,   100, 2000,  0 },
	{ "imu.mot.thr",      "100",           nvChkInt,   32,  2000,  0 },
	{ "imu.still.thr",    "64",            nvChkInt,   32,  2000,  0 },
	{ "imu.step.thr",     "200",           nvChkInt,   50,  2000,  0 },
	{ "imu.step.min",     "10",            nvChkInt,   1,   255,   0 },
	{ "imu.orient.hold",  "500",           nvChkInt,   0,   5000,  0 },
	{ "imu.orient.flat",  "30",            nvChkInt,   5,   80,    0 },
	{ "imu.gcal",         "",              nvChkGcal,  0,   0,     0 },
	{ "run.files",        "4",             nvChkInt,   1,   16,    0 },
	{ "sys.autorun",      "0",             nvChkInt,   0,   1,     0 },
	{ "sys.aron",         "0,255,0",       nvChkRgb,   0,   255,   0 },
	{ "sys.aroff",        "255,0,0",       nvChkRgb,   0,   255,   0 },
	{ "sys.bootcnt",      "0",             nvChkInt,   0,   65535, NV_RO },
};

#define NV_COUNT	(int)(sizeof(s_keys) / sizeof(s_keys[0]))

static EXT_RAM_BSS_ATTR char s_val[NV_COUNT][NV_VAL_MAX];	/* current values */
static EXT_RAM_BSS_ATTR char s_stage[NV_COUNT][NV_VAL_MAX];	/* nvSetMany() working copy */
static char         s_err[80];
static SemaphoreHandle_t s_nvLock;	/* writers (nvSetMany, NV) one at a time - recursive */
static bool         s_dry;		/* nvSetMany(): check only, store nothing */
static EXT_RAM_BSS_ATTR char s_save[NV_COUNT][NV_VAL_MAX];	/* nvResetImport() */
static const char   s_noSet[] = "no settings in file";
static nvs_handle_t s_nvs;
static int          s_order[NV_COUNT];	/* key indices sorted by name (listings) */

static int         nvFind(const char *key);
static void        nvDefault(int i, char *out);
static const char *nvCross(char (*vals)[NV_VAL_MAX]);
static bool        nvParseIp(const char *s, uint32_t *ip);
static const char *nvFilePath(const char *name, char *path, size_t n);
static const char *nvCmd(int argc, char *argv[], cmdReply_t reply);
static const char *nvCmd2(int argc, char *argv[], cmdReply_t reply);
static const char *nvSetMany2(int n, const char *keys[], const char *vals[], int *badIndex);

/* ================= Public API ================= */

/* qsort: two key indices by key name, ignoring case */
static int nvOrderCmp(const void *a, const void *b)
{
	return strcasecmp(s_keys[*(const int *)a].key, s_keys[*(const int *)b].key);
}

esp_err_t nvInit(void)
{
	s_nvLock = xSemaphoreCreateRecursiveMutex();
	if (!s_nvLock) {
		return ESP_ERR_NO_MEM;
	}
	for (int i = 0; i < NV_COUNT; i++) {
		s_order[i] = i;
	}
	qsort(s_order, NV_COUNT, sizeof(s_order[0]), nvOrderCmp);

	esp_err_t err = nvs_open(NV_NAMESPACE, NVS_READWRITE, &s_nvs);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "nvs_open: %s", esp_err_to_name(err));
		return err;
	}

	bool gen = false;
	for (int i = 0; i < NV_COUNT; i++) {
		char   raw[NV_VAL_MAX];
		size_t len = sizeof(raw);
		bool   ok  = false;
		if (nvs_get_str(s_nvs, s_keys[i].key, raw, &len) == ESP_OK) {
			ok = (s_keys[i].check(raw, s_keys[i].min, s_keys[i].max, s_val[i]) == NULL);
			if (!ok) {
				ESP_LOGW(TAG, "%s: stored value invalid, using default", s_keys[i].key);
			}
		}
		if (!ok) {
			nvDefault(i, s_val[i]);
			if ((s_keys[i].flags & NV_GEN) && nvs_set_str(s_nvs, s_keys[i].key, s_val[i]) == ESP_OK) {
				gen = true;			/* kept: the random password must not change */
			}
		}
	}
	if (gen) {
		nvs_commit(s_nvs);
	}
	if (nvCrossIp(s_val) != NULL) {				/* ip/mask pair unusable */
		ESP_LOGW(TAG, "wifi.ip/wifi.cidr invalid together, using defaults");
		strcpy(s_val[nvFind("wifi.ip")], "192.168.4.1");
		strcpy(s_val[nvFind("wifi.cidr")], "/24");
	}
	if (nvCrossPins(s_val) != NULL) {			/* UART / button pins clash */
		ESP_LOGW(TAG, "uart.tx/uart.rx/btn.gpio clash, using defaults");
		strcpy(s_val[nvFind("uart.tx")], "43");
		strcpy(s_val[nvFind("uart.rx")], "44");
		strcpy(s_val[nvFind("btn.gpio")], "0 2 4 5 6 7 8 9 10 11");
	}
	if (nvCrossBl(s_val) != NULL) {				/* level above the steps */
		ESP_LOGW(TAG, "scr.bl > scr.bl.steps, using scr.bl.steps");
		strcpy(s_val[nvFind("scr.bl")], s_val[nvFind("scr.bl.steps")]);
	}

	return cmdRegister("NV", CMD_G_SYSTEM, 1, NV_CMD_ARGS, nvCmd,
	                   "NV GET - all settings\n"
	                   "NV GET key|prefix - one setting / every key starting with prefix\n"
	                   "NV SET key value|* - check and store (* = default)\n"
	                   "NV SET btn.gpio g1 g2 .. - the button GPIO list\n"
	                   "NV RESET - all settings to default\n"
	                   "NV RESET key - one setting to default\n"
	                   "NV EXPORT name - write /sys/name.nvram\n"
	                   "NV IMPORT name - load /sys/name.nvram");
}

const char *nvGet(const char *key)
{
	int i = nvFind(key);
	return (i < 0) ? NULL : s_val[i];
}

int nvGetInt(const char *key)
{
	const char *v = nvGet(key);
	return v ? atoi(v) : 0;
}

float nvGetFloat(const char *key)
{
	const char *v = nvGet(key);
	return v ? strtof(v, NULL) : 0.0f;
}

const char *nvSetMany(int n, const char *keys[], const char *vals[], int *badIndex)
{
	xSemaphoreTakeRecursive(s_nvLock, portMAX_DELAY);
	const char *err = nvSetMany2(n, keys, vals, badIndex);
	xSemaphoreGiveRecursive(s_nvLock);
	return err;
}

static const char *nvSetMany2(int n, const char *keys[], const char *vals[], int *badIndex)
{
	if (badIndex) {
		*badIndex = -1;
	}
	memcpy(s_stage, s_val, sizeof(s_stage));

	for (int k = 0; k < n; k++) {
		int i = nvFind(keys[k]);
		if (badIndex) {
			*badIndex = k;
		}
		if (i < 0) {
			snprintf(s_err, sizeof(s_err), "unknown key %s", keys[k]);
			return s_err;
		}
		const char *in = vals[k];
		char        def[NV_VAL_MAX];
		if (strcmp(in, "*") == 0) {			/* "*" = the key's default */
			nvDefault(i, def);
			in = def;
		}
		const char *e = s_keys[i].check(in, s_keys[i].min, s_keys[i].max, s_stage[i]);
		if (e) {
			snprintf(s_err, sizeof(s_err), "%s %s", s_keys[i].key, e);
			return s_err;
		}
	}
	if (badIndex) {
		*badIndex = -1;
	}
	const char *e = nvCross(s_stage);
	if (e || s_dry) {
		return e;
	}

	bool changed = false;
	for (int i = 0; i < NV_COUNT; i++) {
		if (strcmp(s_stage[i], s_val[i]) != 0) {
			if (nvs_set_str(s_nvs, s_keys[i].key, s_stage[i]) != ESP_OK) {
				return "NV write failed";
			}
			strcpy(s_val[i], s_stage[i]);
			changed = true;
		}
	}
	if (changed && nvs_commit(s_nvs) != ESP_OK) {
		return "NV write failed";
	}
	return NULL;
}

void nvUnescape(char *s)
{
	char *d = s;
	for (; *s; s++) {
		if (s[0] == '\\' && s[1] == '#') {
			s++;
		}
		*d++ = *s;
	}
	*d = '\0';
}

const char *nvResetAll(void)
{
	if (nvs_erase_all(s_nvs) != ESP_OK) {
		return "NV write failed";
	}
	for (int i = 0; i < NV_COUNT; i++) {
		if (!(s_keys[i].flags & NV_RO)) {				/* firmware-owned: keep */
			nvDefault(i, s_val[i]);
		}
		if ((s_keys[i].flags & (NV_RO | NV_GEN)) &&			/* kept / per board: stored */
		    nvs_set_str(s_nvs, s_keys[i].key, s_val[i]) != ESP_OK) {
			return "NV write failed";
		}
	}
	return (nvs_commit(s_nvs) == ESP_OK) ? NULL : "NV write failed";
}

const char *nvBackup(char *name, size_t n)
{
	sdLock();
	if (sdEnsureMounted() != ESP_OK) {
		sdUnlock();
		return "no SD card";
	}
	if (mkdir(NV_DIR, 0777) != 0 && errno != EEXIST) {
		sdUnlock();
		return "cannot create /sys";
	}
	const char *e = sysTimestampFile(NV_DIR, NV_EXT, name, n);
	sdUnlock();
	return e ? e : nvExport(name);
}

const char *nvResetImport(const char *name)
{
	/* check the file against the defaults first (nothing stored) */
	memcpy(s_save, s_val, sizeof(s_save));
	for (int i = 0; i < NV_COUNT; i++) {
		if (!(s_keys[i].flags & NV_RO)) {
			nvDefault(i, s_val[i]);
		}
	}
	s_dry = true;
	const char *e = nvImport(name, NULL);
	s_dry = false;
	memcpy(s_val, s_save, sizeof(s_val));
	bool empty = (e == s_noSet);
	if (e && !empty) {
		return e;
	}
	e = nvResetAll();
	if (!e && !empty) {
		e = nvImport(name, NULL);
	}
	return e;
}

/* ================= Checkers ================= */

static const char *nvChkText(const char *in, int min, int max, char *out)
{
	static char msg[64];
	int len = strlen(in);
	bool ok = (len >= min && len <= max);
	for (int i = 0; ok && i < len; i++) {
		ok = (in[i] > ' ' && in[i] <= '~' &&		/* printable ASCII, no space */
		      in[i] != ':' && in[i] != '|');		/* word separators in scripts */
	}
	if (!ok) {
		snprintf(msg, sizeof(msg), "must be %d..%d chars, no spaces, ':' or '|'", min, max);
		return msg;
	}
	strcpy(out, in);
	return NULL;
}

/* Text graphics table: ascii | dec | utf8 | utf8:variant (glyph.c). */
static const char *nvChkGfx(const char *in, int min, int max, char *out)
{
	if (!glyphNameOk(in)) {
		return "must be ascii | dec | utf8 | utf8:variant (variant 1..26: letters, digits, . _ -)";
	}
	strcpy(out, in);
	return NULL;
}

/* Gyro gains from IMU CAL: empty, or "xxxx,yyyy,zzzz" (hex X,Y,Z), stored lower case. */
static const char *nvChkGcal(const char *in, int min, int max, char *out)
{
	if (!in[0]) {
		out[0] = 0;
		return NULL;
	}
	bool ok = strlen(in) == 14;
	for (int i = 0; ok && i < 14; i++) {
		ok = (i == 4 || i == 9) ? in[i] == ',' : isxdigit((unsigned char)in[i]);
	}
	if (!ok) {
		return "must be empty or xxxx,yyyy,zzzz (hex)";
	}
	for (int i = 0; i <= 14; i++) {
		out[i] = tolower((unsigned char)in[i]);
	}
	return NULL;
}

/* BLE TX power in dBm: rounded to the radio's steps -24 -21 ... +15 +18 +20 */
static const char *nvChkBlePwr(const char *in, int min, int max, char *out)
{
	static const int steps[] = { -24, -21, -18, -15, -12, -9, -6, -3, 0, 3, 6, 9, 12, 15, 18, 20 };
	char  *end;
	double d = strtod(in, &end);
	if (end == in || *end || d < min - 1.5 || d > max + 1.5) {
		return "must be -24..20 dBm (steps of 3, top step 20)";
	}
	int best = steps[0];
	for (size_t i = 0; i < sizeof(steps) / sizeof(steps[0]); i++) {
		if (fabs(d - steps[i]) < fabs(d - best)) {
			best = steps[i];
		}
	}
	sprintf(out, "%d", best);
	return NULL;
}

/* Header pins a button may use: 0, 2..11, 43, 44 (a UART line: not 0). */
static bool nvPinOk(int g)
{
	return g == 0 || (g >= 2 && g <= 11) || g == 43 || g == 44;
}

static const char *nvChkPin(const char *in, int min, int max, char *out)
{
	int g;
	if (!cmdParseInt(in, 0, 48, &g) || !nvPinOk(g) || g == 0) {	/* 0 = BOOT = button 1 */
		return "must be a header GPIO: 2..11, 43, 44";
	}
	snprintf(out, NV_VAL_MAX, "%d", g);
	return NULL;
}

/* "0 g2 .. gN": min..max GPIOs, the first 0 (BOOT = button 1), no repeats. */
static const char *nvChkBtnGpio(const char *in, int min, int max, char *out)
{
	int         g[16], n = 0, len = 0;
	const char *p = in;
	for (;;) {
		while (*p == ' ') {
			p++;
		}
		if (!*p) {
			break;
		}
		char *end;
		long v = strtol(p, &end, 10);
		if (end == p || (*end && *end != ' ') || n >= max || !nvPinOk((int)v)) {
			return "must be 1..10 header GPIOs (0, 2..11, 43, 44), the first 0";
		}
		for (int i = 0; i < n; i++) {
			if (g[i] == v) {
				return "has a GPIO twice";
			}
		}
		g[n++] = (int)v;
		p = end;
	}
	if (n < min || g[0] != 0) {
		return "must be 1..10 header GPIOs (0, 2..11, 43, 44), the first 0";
	}
	for (int i = 0; i < n; i++) {
		len += snprintf(out + len, NV_VAL_MAX - len, "%s%d", i ? " " : "", g[i]);
	}
	return NULL;
}

static const char *nvChkInt(const char *in, int min, int max, char *out)
{
	static char msg[32];
	int v;
	if (!cmdParseInt(in, min, max, &v)) {
		snprintf(msg, sizeof(msg), "must be %d..%d", min, max);
		return msg;
	}
	snprintf(out, NV_VAL_MAX, "%d", v);
	return NULL;
}

static const char *nvChkIp(const char *in, int min, int max, char *out)
{
	uint32_t ip;
	if (!nvParseIp(in, &ip)) {
		return "must be a.b.c.d";
	}
	uint8_t a = ip >> 24;
	if (a == 0 || a == 127 || a >= 224) {
		return "not a usable address";
	}
	snprintf(out, NV_VAL_MAX, "%u.%u.%u.%u",
	         (unsigned)(ip >> 24), (unsigned)(ip >> 16) & 0xFF, (unsigned)(ip >> 8) & 0xFF, (unsigned)ip & 0xFF);
	return NULL;
}

static const char *nvChkMask(const char *in, int min, int max, char *out)
{
	int v;
	if (!cmdParseInt(in[0] == '/' ? in + 1 : in, min, max, &v)) {
		return "must be /8../30";
	}
	snprintf(out, NV_VAL_MAX, "/%d", v);
	return NULL;
}

static const char *nvChkPwr(const char *in, int min, int max, char *out)
{
	char *end;
	float v = strtof(in, &end);
	if (end == in || *end || !(v >= min && v <= max)) {
		return "must be 2..20 dBm";
	}
	int q = (int)lroundf(v * 4.0f);				/* 0.25 dBm steps */
	if (q % 4 == 0) {
		snprintf(out, NV_VAL_MAX, "%d", q / 4);
	} else if (q % 2 == 0) {
		snprintf(out, NV_VAL_MAX, "%d.5", q / 4);
	} else {
		snprintf(out, NV_VAL_MAX, "%d.%d", q / 4, (q % 4) * 25);
	}
	return NULL;
}

static const char *nvChkUi(const char *in, int min, int max, char *out)
{
	if (strcasecmp(in, "BLE") == 0) {
		strcpy(out, "BLE");
	} else if (strcasecmp(in, "TELNET") == 0) {
		strcpy(out, "TELNET");
	} else if (strcasecmp(in, "WEB") == 0) {
		strcpy(out, "WEB");
	} else if (strcasecmp(in, "UART") == 0) {
		strcpy(out, "UART");
	} else if (strcasecmp(in, "USB") == 0) {
		strcpy(out, "USB");
	} else if (strcasecmp(in, "MSC") == 0) {
		strcpy(out, "MSC");
	} else {
		return "must be BLE|TELNET|WEB|UART|USB|MSC";
	}
	return NULL;
}

static const char *nvChkRatio(const char *in, int min, int max, char *out)
{
	char *end;
	float v = strtof(in, &end);
	if (end == in || *end || !(v >= 0.001f && v <= 0.5f)) {
		return "must be 0.001..0.5";
	}
	snprintf(out, NV_VAL_MAX, "%g", v);
	return NULL;
}

/* A colour: 0, r,g,b, RRGGBB or @h,s,l (cmdParseColour); stored as typed. */
static const char *nvChkRgb(const char *in, int min, int max, char *out)
{
	uint8_t c[3];
	if (!cmdParseColour(in, c)) {
		return "must be 0, r,g,b, RRGGBB or @h,s,l";
	}
	snprintf(out, NV_VAL_MAX, "%s", in);		/* kept as typed */
	return NULL;
}

/* min * 2^k within min..max (e.g. 2 4 8 16, or 28 56 ... 896). */
static const char *nvChkDbl(const char *in, int min, int max, char *out)
{
	static char msg[64];
	int v;
	if (cmdParseInt(in, min, max, &v) && v % min == 0 && ((v / min) & (v / min - 1)) == 0) {
		snprintf(out, NV_VAL_MAX, "%d", v);
		return NULL;
	}
	int n = snprintf(msg, sizeof(msg), "must be");
	for (int x = min; x <= max && n < (int)sizeof(msg); x *= 2) {
		n += snprintf(msg + n, sizeof(msg) - n, "%s%d", x == min ? " " : "|", x);
	}
	return msg;
}

/* Standard UART speeds. */
static const char *nvChkBaud(const char *in, int min, int max, char *out)
{
	static const int rates[] = { 9600, 19200, 38400, 57600, 115200, 230400, 460800, 921600 };
	int v;
	if (cmdParseInt(in, 9600, 921600, &v)) {
		for (size_t i = 0; i < sizeof(rates) / sizeof(rates[0]); i++) {
			if (v == rates[i]) {
				snprintf(out, NV_VAL_MAX, "%d", v);
				return NULL;
			}
		}
	}
	return "must be 9600|19200|38400|57600|115200|230400|460800|921600";
}

/* Decimal with at most one decimal place; min/max in tenths. */
static const char *nvChkTenth(const char *in, int min, int max, char *out)
{
	static char msg[64];
	char *end;
	float v = strtof(in, &end);
	int   t = (int)lroundf(v * 10.0f);
	if (end == in || *end || in[0] == '-' || in[0] == '+' || fabsf(v * 10.0f - t) > 0.001f ||
	    t < min || t > max) {
		snprintf(msg, sizeof(msg), "must be %d.%d..%d.%d (one decimal)", min / 10, min % 10, max / 10, max % 10);
		return msg;
	}
	snprintf(out, NV_VAL_MAX, "%d.%d", t / 10, t % 10);
	return NULL;
}

/* ================= Internals ================= */

/* Default of key i: the table's, or per board (NV_GEN): wifi.ssid / ble.name
 * "CS_wave_" + the last 3 octets of the Wi-Fi AP / BT MAC (lower-case hex),
 * wifi.pwd "ChangeMe_" + a new random 1000..9999. */
static void nvDefault(int i, char *out)
{
	if (!(s_keys[i].flags & NV_GEN)) {
		strcpy(out, s_keys[i].def);
	} else if (strcmp(s_keys[i].key, "wifi.pwd") == 0) {
		snprintf(out, NV_VAL_MAX, "ChangeMe_%u", (unsigned)(1000 + esp_random() % 9000));
	} else {
		uint8_t mac[6] = { 0 };
		esp_read_mac(mac, strcmp(s_keys[i].key, "ble.name") == 0 ? ESP_MAC_BT : ESP_MAC_WIFI_SOFTAP);
		snprintf(out, NV_VAL_MAX, "CS_wave_%02x-%02x-%02x", mac[3], mac[4], mac[5]);
	}
}

static int nvFind(const char *key)
{
	for (int i = 0; i < NV_COUNT; i++) {
		if (strcasecmp(key, s_keys[i].key) == 0) {
			return i;
		}
	}
	return -1;
}

/* Checks across keys: wifi.ip must be a host address in its wifi.cidr network. */
static const char *nvCross(char (*vals)[NV_VAL_MAX])
{
	const char *e = nvCrossIp(vals);
	if (!e) {
		e = nvCrossPins(vals);
	}
	return e ? e : nvCrossBl(vals);
}

/* scr.bl (boot backlight level) 0..scr.bl.steps. */
static const char *nvCrossBl(char (*vals)[NV_VAL_MAX])
{
	return atoi(vals[nvFind("scr.bl")]) > atoi(vals[nvFind("scr.bl.steps")]) ? "scr.bl must be 0..scr.bl.steps" : NULL;
}

/* uart.tx != uart.rx, and neither in btn.gpio. */
static const char *nvCrossPins(char (*vals)[NV_VAL_MAX])
{
	int tx = atoi(vals[nvFind("uart.tx")]), rx = atoi(vals[nvFind("uart.rx")]);
	if (tx == rx) {
		return "uart.tx and uart.rx must differ";
	}
	const char *p = vals[nvFind("btn.gpio")];
	while (*p) {
		char *end;
		long g = strtol(p, &end, 10);
		if (end == p) {
			break;
		}
		if (g == tx || g == rx) {
			snprintf(s_err, sizeof(s_err), "GPIO%ld is in btn.gpio and is a UART pin", g);
			return s_err;
		}
		p = end;
	}
	return NULL;
}

static const char *nvCrossIp(char (*vals)[NV_VAL_MAX])
{
	uint32_t ip;
	int      bits = atoi(vals[nvFind("wifi.cidr")] + 1);
	uint32_t host = (1u << (32 - bits)) - 1;

	if (!nvParseIp(vals[nvFind("wifi.ip")], &ip) || (ip & host) == 0 || (ip & host) == host) {
		return "wifi.ip is not a host address for wifi.cidr";
	}
	return NULL;
}

/* Strict a.b.c.d, each 0..255. */
static bool nvParseIp(const char *s, uint32_t *ip)
{
	uint32_t v = 0;
	for (int part = 0; part < 4; part++) {
		if (*s < '0' || *s > '9') {
			return false;
		}
		int n = 0, digits = 0;
		while (*s >= '0' && *s <= '9') {
			n = n * 10 + (*s++ - '0');
			if (++digits > 3 || n > 255) {
				return false;
			}
		}
		v = (v << 8) | n;
		if (part < 3 && *s++ != '.') {
			return false;
		}
	}
	if (*s) {
		return false;
	}
	*ip = v;
	return true;
}

/* SD:/sys/<name>[.nvram]. Returns NULL or an error. */
static const char *nvFilePath(const char *name, char *path, size_t n)
{
	size_t len = strlen(name);
	if (len == 0 || len > 40 || strpbrk(name, "/\\:")) {
		return "bad file name";
	}
	bool hasExt = len >= strlen(NV_EXT) && strcasecmp(name + len - strlen(NV_EXT), NV_EXT) == 0;
	snprintf(path, n, "%s/%s%s", NV_DIR, name, hasExt ? "" : NV_EXT);
	return NULL;
}

const char *nvExport(const char *name)
{
	char path[96], file[SD_NAME_MAX];
	const char *e = sdNameMake(name, NV_EXT, file, sizeof(file));	/* new file: restricted name */
	if (e) {
		return e;
	}
	nvFilePath(file, path, sizeof(path));

	sdLock();
	if (sdEnsureMounted() != ESP_OK) {
		sdUnlock();
		return "no SD card";
	}
	if (mkdir(NV_DIR, 0777) != 0 && errno != EEXIST) {
		sdUnlock();
		return "cannot create /sys";
	}
	FILE *f = fopen(path, "w");
	if (!f) {
		sdUnlock();
		return "cannot write file";
	}
	bool ok = true;
	for (int o = 0; o < NV_COUNT && ok; o++) {
		int i = s_order[o];				/* sorted by name */
		ok = fprintf(f, "%s%s=%s\n", (s_keys[i].flags & NV_SECRET) ? "!" : "", s_keys[i].key, s_val[i]) > 0;
	}
	ok = (fclose(f) == 0) && ok;
	sdUnlock();
	return ok ? NULL : "cannot write file";
}

const char *nvImport(const char *name, cmdReply_t reply)
{
	/* Big buffers are static (PSRAM), not on the stack: the SD manager's
	 * Import runs this in the web server task (small stack). One import at a
	 * time: the console's NV IMPORT is refused while the SD manager is open. */
	static EXT_RAM_BSS_ATTR char skipped[NV_FILE_LINE];	/* read-only keys found */
	static EXT_RAM_BSS_ATTR char redacted[NV_FILE_LINE];	/* keys whose value is [redacted] */
	static EXT_RAM_BSS_ATTR char unknown[NV_FILE_LINE];	/* keys this firmware does not have */
	static EXT_RAM_BSS_ATTR char lines[NV_FILE_PAIRS][NV_FILE_LINE];
	static EXT_RAM_BSS_ATTR char buf[NV_FILE_LINE];
	static EXT_RAM_BSS_ATTR char text[NV_FILE_LINE + 40];
	static int   lineNo[NV_FILE_PAIRS];
	static const char *keys[NV_FILE_PAIRS], *vals[NV_FILE_PAIRS];
	int          n = 0, no = 0;
	char         path[96];

	skipped[0]  = '\0';
	redacted[0] = '\0';
	unknown[0]  = '\0';

	const char *e = nvFilePath(name, path, sizeof(path));
	if (e) {
		return e;
	}

	sdLock();
	if (sdEnsureMounted() != ESP_OK) {
		sdUnlock();
		return "no SD card";
	}
	FILE *f = fopen(path, "r");
	if (!f) {
		sdUnlock();
		return "file not found";
	}

	e = NULL;
	while (!e && fgets(buf, sizeof(buf), f)) {
		no++;
		char *s = buf;
		while (*s == ' ' || *s == '\t') s++;
		char *t = s + strlen(s);
		while (t > s && (t[-1] == '\n' || t[-1] == '\r' || t[-1] == ' ' || t[-1] == '\t')) *--t = '\0';
		if (*s == '\0' || *s == '#') {
			continue;				/* blank / comment */
		}
		if (*s == '!') {
			s++;					/* "!key=value": FCAT redacts it */
		}
		char *eq = strchr(s, '=');
		if (!eq || n >= NV_FILE_PAIRS) {
			snprintf(s_err, sizeof(s_err), "line %d: %s", no, eq ? "too many lines" : "expected key=value");
			e = s_err;
			break;
		}
		strcpy(lines[n], s);
		char *k = lines[n], *v = lines[n] + (eq - s);
		*v++ = '\0';
		for (char *x = v - 2; x >= k && (*x == ' ' || *x == '\t'); x--) *x = '\0';	/* trim key */
		while (*v == ' ' || *v == '\t') v++;					/* trim value */
		int ki = nvFind(k);
		if (strcmp(v, "[redacted]") == 0) {		/* copied from FCAT / the viewer: not a value */
			if (!strstr(redacted, k) && strlen(redacted) + strlen(k) + 2 < sizeof(redacted)) {
				strcat(redacted, " ");
				strcat(redacted, k);
			}
			continue;				/* key keeps its value */
		}
		if (ki < 0) {					/* not a key (any more): warn, skip */
			if (!strstr(unknown, k) && strlen(unknown) + strlen(k) + 2 < sizeof(unknown)) {
				strcat(unknown, " ");
				strcat(unknown, k);
			}
			continue;
		}
		if (s_keys[ki].flags & NV_RO) {
			if (!strstr(skipped, s_keys[ki].key) &&
			    strlen(skipped) + strlen(s_keys[ki].key) + 2 < sizeof(skipped)) {
				strcat(skipped, " ");
				strcat(skipped, s_keys[ki].key);
			}
			continue;				/* firmware-owned: ignored */
		}
		keys[n]   = k;
		vals[n]   = v;
		lineNo[n] = no;
		n++;
	}
	fclose(f);
	sdUnlock();
	if (e) {
		return e;
	}
	if (redacted[0] && !s_dry) {
		ESP_LOGW(TAG, "%s:%s ignored (redacted)", name, redacted);
	}
	if (redacted[0] && reply && !s_dry) {
		snprintf(text, sizeof(text), "warning:%s ignored (redacted)\n", redacted);
		reply(text);
	}
	if (unknown[0] && !s_dry) {
		ESP_LOGW(TAG, "%s:%s ignored (unknown)", name, unknown);
	}
	if (unknown[0] && reply && !s_dry) {
		snprintf(text, sizeof(text), "warning:%s ignored (unknown)\n", unknown);
		reply(text);
	}
	if (n == 0) {
		return s_noSet;
	}

	int bad;
	e = nvSetMany(n, keys, vals, &bad);
	if (e && bad >= 0) {
		static char msg[sizeof(s_err) + 16];
		snprintf(msg, sizeof(msg), "line %d: %s", lineNo[bad], e);
		return msg;
	}
	if (!e && skipped[0] && reply && !s_dry) {
		snprintf(text, sizeof(text), "warning:%s ignored (read-only)\n", skipped);
		reply(text);
	}
	return e;
}

/* ================= Command ================= */

static const char *nvCmd(int argc, char *argv[], cmdReply_t reply)
{
	xSemaphoreTakeRecursive(s_nvLock, portMAX_DELAY);	/* one NV command at a time (statics, files) */
	const char *err = nvCmd2(argc, argv, reply);
	xSemaphoreGiveRecursive(s_nvLock);
	return err;
}

static const char *nvCmd2(int argc, char *argv[], cmdReply_t reply)
{
	const char *sub = argv[0];
	char        text[NV_VAL_MAX + 24];

	if (strcasecmp(sub, "SET") == 0 && argc >= 3) {
		char joined[NV_VAL_MAX];			/* several words (btn.gpio): one value */
		int  len = 0;
		for (int a = 2; a < argc; a++) {
			nvUnescape(argv[a]);
			int w = snprintf(joined + len, sizeof(joined) - len, "%s%s", a > 2 ? " " : "", argv[a]);
			if (w < 0 || w >= (int)sizeof(joined) - len) {
				return "value too long";
			}
			len += w;
		}
		int i = nvFind(argv[1]);
		if (i >= 0 && (s_keys[i].flags & NV_RO)) {
			return "read-only key";
		}
		const char *k[] = { argv[1] }, *v[] = { joined };
		return nvSetMany(1, k, v, NULL);
	}
	if (strcasecmp(sub, "GET") == 0 && argc <= 2) {
		if (argc == 2) {
			int i = nvFind(argv[1]);
			if (i >= 0) {				/* NV GET key: the value only */
				snprintf(text, sizeof(text), "%s\n", s_val[i]);
				reply(text);
				return NULL;
			}
		}
		/* NV GET: all; NV GET xxx: every key starting with xxx (key=value lines) */
		size_t plen  = (argc == 2) ? strlen(argv[1]) : 0;
		bool   found = false;
		for (int o = 0; o < NV_COUNT; o++) {
			int i = s_order[o];			/* sorted by name */
			if (plen == 0 || strncasecmp(s_keys[i].key, argv[1], plen) == 0) {
				snprintf(text, sizeof(text), "%s=%s\n", s_keys[i].key, s_val[i]);
				reply(text);
				found = true;
			}
		}
		if (argc == 2 && !found) {
			snprintf(s_err, sizeof(s_err), "unknown key %s", argv[1]);
			return s_err;
		}
		return NULL;
	}
	if (strcasecmp(sub, "RESET") == 0 && argc <= 2) {
		if (argc == 2) {
			int i = nvFind(argv[1]);
			if (i < 0) {
				snprintf(s_err, sizeof(s_err), "unknown key %s", argv[1]);
				return s_err;
			}
			if ((s_keys[i].flags & NV_RO)) {
				return "read-only key";
			}
			const char *k[] = { s_keys[i].key }, *v[] = { "*" };
			return nvSetMany(1, k, v, NULL);
		}
		return nvResetAll();
	}
	if (strcasecmp(sub, "EXPORT") == 0 && argc == 2) {
		return nvExport(argv[1]);
	}
	if (strcasecmp(sub, "IMPORT") == 0 && argc == 2) {
		return nvImport(argv[1], reply);
	}
	return "usage: NV SET key value|g1 g2 .. | GET [key] | RESET [key] | EXPORT name | IMPORT name";
}
