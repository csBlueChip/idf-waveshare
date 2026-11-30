#include "glyph.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "ansi.h"
#include "cmd.h"
#include "nv.h"
#include "sd.h"
#include "ui.h"

#define TAG		"glyph"
#define GLYPH_DIR	SD_MOUNT_POINT "/sys"
#define GLYPH_DEF_FILE	"graphics.cfg"
#define GLYPH_BYTES	15		/* one glyph's output */
#define GLYPH_FILE_MAX	(16 * 1024)	/* a .cfg file */
#define GLYPH_VAR_MAX	26		/* utf8:<variant> */
#define GLYPH_ALIAS_MAX	4		/* alias -> alias -> ... */
#define GLYPH_IMG_DIR	SD_MOUNT_POINT "/images"
#define GLYPH_IMG_MAX	(64 * 1024)	/* a .gfx file */
#define GLYPH_SEC_MAX	31		/* [type|name] */
#define GLYPH_LINE_MAX	200		/* a .gfx line */

/* built-in tables, codes in ANSI_GLYPH_CODES order: 7 8 9 4 5 6 1 2 3 - | # < > ^ v */
static const char *const s_bAscii[ANSI_GLYPHS] = {
	",", "+", ".", "+", "+", "+", "`", "+", "'", "-", "|", "#", "<", ">", "^", "v",
};
#define DEC(c)	"\x1b(0" c "\x1b(B"
static const char *const s_bDec[ANSI_GLYPHS] = {	/* VT100 has no arrows: ascii */
	DEC("l"), DEC("w"), DEC("k"), DEC("t"), DEC("n"), DEC("u"), DEC("m"), DEC("v"), DEC("j"),
	DEC("q"), DEC("x"), DEC("a"), NULL, NULL, NULL, NULL,
};
static const char *const s_bUtf8[ANSI_GLYPHS] = {	/* utf8:dbl.thn.50 */
	"\xE2\x95\x94", "\xE2\x95\xA6", "\xE2\x95\x97", "\xE2\x95\xA0", "\xE2\x95\xAC", "\xE2\x95\xA3",
	"\xE2\x95\x9A", "\xE2\x95\xA9", "\xE2\x95\x9D", "\xE2\x95\x90", "\xE2\x95\x91", "\xE2\x96\x92",
	"\xE2\x86\x90", "\xE2\x86\x92", "\xE2\x86\x91", "\xE2\x86\x93",
};

static const struct { int ui; const char *name, *key; } s_uis[] = {
	{ UI_UART, "uart", "uart.gfx.ui" }, { UI_USB, "usb", "usb.gfx.ui" }, { UI_TELNET, "telnet", "telnet.gfx.ui" },
	{ UI_WEB, "web", NULL },            { UI_BLE, "ble", "ble.gfx.ui" },
};
#define GLYPH_UIS	(int)(sizeof(s_uis) / sizeof(s_uis[0]))

static SemaphoreHandle_t s_lock;
static SemaphoreHandle_t s_loadLock;			/* one table load at a time */
static char              s_file[40] = GLYPH_DEF_FILE;	/* in SD:/sys */
static unsigned          s_gen = 1;			/* file / settings changed */
static char              s_mode[GLYPH_NAME_MAX + 1];	/* GFX MODE (session) */
static int               s_modeUi = -1;
static char              s_tab[ANSI_GLYPHS][GLYPH_BYTES + 1];	/* the active table */
static char              s_tabName[GLYPH_NAME_MAX + 1];
static unsigned          s_tabGen;

static const char *glyphCmd(int argc, char *argv[], cmdReply_t reply);
static const char *glyphNameFor(int ui);
static void        glyphLoad(const char *name, const char *file, char tab[][GLYPH_BYTES + 1]);
static char       *glyphReadFile(const char *dir, const char *file, size_t max, const char **err);
static bool        glyphFind(const char *buf, const char *name, int depth, const char **body);
static int         glyphParse(const char *body, char tab[][GLYPH_BYTES + 1], int line0, cmdReply_t reply);
static const char *glyphShowCmd(const char *file, const char *name, cmdReply_t reply);
static const char *glyphExists(const char *name);

/* ================= Public API ================= */

esp_err_t glyphInit(void)
{
	s_lock     = xSemaphoreCreateMutex();
	s_loadLock = xSemaphoreCreateMutex();
	if (!s_lock || !s_loadLock) {
		return ESP_ERR_NO_MEM;
	}
	return cmdRegister("GFX", CMD_G_OUTPUT, 0, 3, glyphCmd,
	                   "GFX - text graphics table per UI\n"
	                   "GFX UART|USB|TELNET|BLE name - set a UI's table (NV)\n"
	                   "GFX MODE name - this UI's table, this session\n"
	                   "GFX LOAD - tables from /sys/graphics.cfg\n"
	                   "GFX LOAD file - tables from /sys/file.cfg\n"
	                   "GFX SHOW file - section names of /images/file.gfx\n"
	                   "GFX SHOW file name - print a section");
}

bool glyphNameOk(const char *name)
{
	if (!strcasecmp(name, "ascii") || !strcasecmp(name, "dec") || !strcasecmp(name, "utf8")) {
		return true;
	}
	if (strncasecmp(name, "utf8:", 5) != 0) {
		return false;
	}
	size_t l = strlen(name + 5);
	if (l == 0 || l > GLYPH_VAR_MAX) {
		return false;
	}
	for (const char *p = name + 5; *p; p++) {
		if (!isalnum((unsigned char)*p) && *p != '.' && *p != '_' && *p != '-') {
			return false;
		}
	}
	return true;
}

char *glyphApply(const char *text, int ui)
{
	if (!ansiGlyphHas(text) || !s_lock) {
		return NULL;
	}
	char     name[GLYPH_NAME_MAX + 1], file[sizeof(s_file)];
	unsigned gen;
	xSemaphoreTake(s_lock, portMAX_DELAY);
	snprintf(name, sizeof(name), "%s", glyphNameFor(ui));
	snprintf(file, sizeof(file), "%s", s_file);
	gen = s_gen;
	bool need = (s_tabGen != gen || strcasecmp(name, s_tabName) != 0);
	xSemaphoreGive(s_lock);
	if (need) {					/* read the card without s_lock (sdLock order) */
		static char tab[ANSI_GLYPHS][GLYPH_BYTES + 1];	/* s_loadLock */
		xSemaphoreTake(s_loadLock, portMAX_DELAY);
		glyphLoad(name, file, tab);
		xSemaphoreTake(s_lock, portMAX_DELAY);
		memcpy(s_tab, tab, sizeof(s_tab));
		snprintf(s_tabName, sizeof(s_tabName), "%s", name);
		s_tabGen = gen;
		xSemaphoreGive(s_lock);
		xSemaphoreGive(s_loadLock);
	}
	xSemaphoreTake(s_lock, portMAX_DELAY);
	size_t len = 0;
	for (const char *p = text; *p; p++) {
		int i = ansiGlyphIndex((unsigned char)*p);
		len += (i >= 0) ? strlen(s_tab[i]) : 1;
	}
	char *out = malloc(len + 1);
	if (out) {
		char *o = out;
		for (const char *p = text; *p; p++) {
			int i = ansiGlyphIndex((unsigned char)*p);
			if (i >= 0) {
				size_t l = strlen(s_tab[i]);
				memcpy(o, s_tab[i], l);
				o += l;
			} else {
				*o++ = *p;
			}
		}
		*o = '\0';
	}
	xSemaphoreGive(s_lock);
	return out;
}

char *glyphApplyTable(const char *text, const char *name)
{
	static char     tab[ANSI_GLYPHS][GLYPH_BYTES + 1];	/* s_loadLock */
	static char     tabName[GLYPH_NAME_MAX + 1];
	static unsigned tabGen;
	if (!ansiGlyphHas(text) || !s_lock) {
		return NULL;
	}
	char     file[sizeof(s_file)];
	unsigned gen;
	xSemaphoreTake(s_lock, portMAX_DELAY);
	snprintf(file, sizeof(file), "%s", s_file);
	gen = s_gen;
	xSemaphoreGive(s_lock);
	xSemaphoreTake(s_loadLock, portMAX_DELAY);
	if (tabGen != gen || strcasecmp(name, tabName) != 0) {
		glyphLoad(name, file, tab);
		snprintf(tabName, sizeof(tabName), "%s", name);
		tabGen = gen;
	}
	size_t len = 0;
	for (const char *p = text; *p; p++) {
		int i = ansiGlyphIndex((unsigned char)*p);
		len += (i >= 0) ? strlen(tab[i]) : 1;
	}
	char *out = malloc(len + 1);
	if (out) {
		char *o = out;
		for (const char *p = text; *p; p++) {
			int i = ansiGlyphIndex((unsigned char)*p);
			if (i >= 0) {
				size_t l = strlen(tab[i]);
				memcpy(o, tab[i], l);
				o += l;
			} else {
				*o++ = *p;
			}
		}
		*o = '\0';
	}
	xSemaphoreGive(s_loadLock);
	return out;
}

const char *glyphActiveName(void)
{
	static char name[GLYPH_NAME_MAX + 1];
	if (!uiHasClient() || !s_lock) {
		return "ascii";
	}
	xSemaphoreTake(s_lock, portMAX_DELAY);
	snprintf(name, sizeof(name), "%s", glyphNameFor(uiActive()));
	xSemaphoreGive(s_lock);
	return name;
}

void glyphSessionEnd(void)
{
	if (!s_lock) {
		return;
	}
	xSemaphoreTake(s_lock, portMAX_DELAY);
	s_mode[0] = '\0';
	s_modeUi  = -1;
	s_gen++;
	xSemaphoreGive(s_lock);
}

/* ================= Internals ================= */

/* The table name ui uses now (GFX MODE, NV, web: utf8). Caller holds s_lock. */
static const char *glyphNameFor(int ui)
{
	if (s_mode[0] && ui == s_modeUi) {
		return s_mode;
	}
	for (int i = 0; i < GLYPH_UIS; i++) {
		if (s_uis[i].ui == ui) {
			const char *v = s_uis[i].key ? nvGet(s_uis[i].key) : "utf8";
			return (v && glyphNameOk(v)) ? v : "ascii";
		}
	}
	return "ascii";
}

/* tab = table name: the file's section, else the built-in of its kind;
 * codes it lacks: ascii. Reads the card: call without s_lock. */
static void glyphLoad(const char *name, const char *file, char tab[][GLYPH_BYTES + 1])
{
	const char *const *base = !strncasecmp(name, "utf8", 4) ? s_bUtf8 : !strcasecmp(name, "dec") ? s_bDec : s_bAscii;
	for (int i = 0; i < ANSI_GLYPHS; i++) {
		snprintf(tab[i], GLYPH_BYTES + 1, "%s", base[i] ? base[i] : s_bAscii[i]);
	}
	const char *err;
	char       *buf = glyphReadFile(GLYPH_DIR, file, GLYPH_FILE_MAX, &err);
	const char *body;
	if (buf && glyphFind(buf, name, 0, &body)) {
		for (int i = 0; i < ANSI_GLYPHS; i++) {
			snprintf(tab[i], GLYPH_BYTES + 1, "%s", s_bAscii[i]);	/* from the file: ascii base */
		}
		glyphParse(body, tab, 0, NULL);
	}
	free(buf);
}

/* SD:dir/file (at most max bytes) into a PSRAM buffer (NUL added). NULL + *err if not. */
static char *glyphReadFile(const char *dir, const char *file, size_t max, const char **err)
{
	static char msg[80];
	char        path[sizeof(GLYPH_IMG_DIR) + 48];
	struct stat st;
	char       *buf = NULL;

	snprintf(path, sizeof(path), "%s/%s", dir, file);
	snprintf(msg, sizeof(msg), "file not found: %s", path + strlen(SD_MOUNT_POINT));
	*err = msg;
	sdLock();
	if (sdEnsureMounted() != ESP_OK) {
		*err = "no SD card";
	} else if (stat(path, &st) == 0 && S_ISREG(st.st_mode)) {
		if ((size_t)st.st_size > max) {
			snprintf(msg, sizeof(msg), "file too big (max %u KB)", (unsigned)(max / 1024));
			*err = msg;
		} else if ((buf = heap_caps_malloc(st.st_size + 1, MALLOC_CAP_SPIRAM)) == NULL) {
			*err = "out of memory";
		} else {
			FILE  *f = fopen(path, "rb");
			size_t n = f ? fread(buf, 1, st.st_size, f) : 0;
			if (f) {
				fclose(f);
			}
			buf[n] = '\0';
			*err   = NULL;
		}
	}
	sdUnlock();
	return buf;
}

/* Section [name] in buf (or [name=other]: other, up to GLYPH_ALIAS_MAX deep):
 * *body = the text after its header line. */
static bool glyphFind(const char *buf, const char *name, int depth, const char **body)
{
	size_t nl = strlen(name);
	for (const char *l = buf; *l; l += strcspn(l, "\n"), l += (*l == '\n')) {
		const char *p = l;
		while (*p == ' ' || *p == '\t') {
			p++;
		}
		if (*p != '[') {
			continue;
		}
		p++;
		size_t hl = strcspn(p, "]=\n");
		if (hl != nl || strncasecmp(p, name, nl) != 0) {
			continue;
		}
		if (p[hl] == '=') {				/* alias */
			char        to[GLYPH_NAME_MAX + 1];
			const char *t  = p + hl + 1;
			size_t      tl = strcspn(t, "]\n");
			if (tl == 0 || tl > GLYPH_NAME_MAX || depth >= GLYPH_ALIAS_MAX) {
				return false;
			}
			snprintf(to, sizeof(to), "%.*s", (int)tl, t);
			return glyphFind(buf, to, depth + 1, body);
		}
		const char *e = strchr(p, '\n');
		*body = e ? e + 1 : p + strlen(p);
		return true;
	}
	return false;
}

/* Entries of one section (to the next [ line / the end). tab: into it (NULL: check only).
 * reply: warnings (bad entries) as "warning: line N: x ignored (why)". */
static int glyphParse(const char *body, char tab[][GLYPH_BYTES + 1], int line0, cmdReply_t reply)
{
	int         bad  = 0, line = line0;
	const char *p    = body;
	bool        bol  = true;			/* at the start of a line */
	char        msg[96];

	while (*p) {
		if (*p == '\n') {
			line++;
			bol = true;
			p++;
			continue;
		}
		if (*p == ' ' || *p == '\t' || *p == '\r') {
			p++;
			continue;
		}
		if (bol && *p == '[') {
			break;					/* next section */
		}
		bol = false;
		if (*p == '#' && (p[1] == ' ' || p[1] == '\t' || p[1] == '\r' || p[1] == '\n' || p[1] == '\0')) {
			p += strcspn(p, "\n");			/* comment */
			continue;
		}
		size_t      tl  = strcspn(p, " \t\r\n");
		const char *why = NULL;
		char        out[GLYPH_BYTES + 1];
		size_t      o   = 0;
		int         gi  = -1;
		const char *cp  = strchr(ANSI_GLYPH_CODES, *p);
		if (tl < 3 || p[1] != '=' || !cp || !*p) {
			why = "expected code=bytes";
		} else {
			gi = (int)(cp - ANSI_GLYPH_CODES);
			for (size_t i = 2; i < tl && !why; i++) {
				char c = p[i];
				if (c == '\\' && i + 1 < tl) {
					char e = p[++i];
					if (e == 'e') {
						c = 0x1b;
					} else if (e == 'x' && i + 2 < tl && isxdigit((unsigned char)p[i + 1]) &&
					           isxdigit((unsigned char)p[i + 2])) {
						char hx[3] = { p[i + 1], p[i + 2], '\0' };
						c = (char)strtol(hx, NULL, 16);
						i += 2;
					} else if (e == 'x') {
						why = "bad \\x";
					} else {
						c = e;
					}
				}
				if (!why && (unsigned char)c == 0x1F) {
					why = "byte 0x1F (LCD mirror frames)";
				}
				if (!why) {
					if (o >= GLYPH_BYTES) {
						why = "more than 15 bytes";
					} else {
						out[o++] = c;
					}
				}
			}
		}
		if (why) {
			bad++;
			if (reply) {
				snprintf(msg, sizeof(msg), "warning: line %d: %.*s ignored (%s)\n", line + 1, (int)(tl > 24 ? 24 : tl), p, why);
				reply(msg);
			} else {
				ESP_LOGW(TAG, "line %d: entry ignored (%s)", line + 1, why);
			}
		} else if (tab) {
			out[o] = '\0';
			memcpy(tab[gi], out, o + 1);
		}
		p += tl;
	}
	return bad;
}

/* GFX LOAD: check every section of the file (warnings), then use it. */
static const char *glyphLoadCmd(const char *file, cmdReply_t reply)
{
	char name[40];
	size_t l = strlen(file);
	if (l == 0 || l > 32 || strpbrk(file, "/\\:")) {
		return "bad file name";
	}
	bool ext = l > 4 && !strcasecmp(file + l - 4, ".cfg");
	snprintf(name, sizeof(name), "%s%s", file, ext ? "" : ".cfg");
	const char *err;
	char       *buf = glyphReadFile(GLYPH_DIR, name, GLYPH_FILE_MAX, &err);
	if (!buf) {
		return err;
	}
	int line = 0;
	for (const char *l2 = buf; *l2; line++) {		/* every section header: parse its body */
		const char *p = l2;
		while (*p == ' ' || *p == '\t') {
			p++;
		}
		const char *nl = strchr(l2, '\n');
		if (*p == '[' && !strchr(p, ']')) {
			char msg[64];
			snprintf(msg, sizeof(msg), "warning: line %d: no closing ]\n", line + 1);
			reply(msg);
		} else if (*p == '[' && memchr(p, '=', strcspn(p, "\n")) == NULL && nl) {
			glyphParse(nl + 1, NULL, line + 1, reply);
		}
		if (!nl) {
			break;
		}
		l2 = nl + 1;
	}
	free(buf);
	xSemaphoreTake(s_lock, portMAX_DELAY);
	snprintf(s_file, sizeof(s_file), "%s", name);
	s_gen++;
	xSemaphoreGive(s_lock);
	return NULL;
}

/* ---- GFX SHOW: text images in SD:/images/file.gfx ----
 * [type|name] ... [/name] sections (type txt | gfx | utf8, name case-insensitive,
 * the first of a name counts); outside them blank lines and # comments only. */

typedef struct {
	const char *p;		/* the line (not NUL terminated) */
	size_t      len;
} gline_t;

/* Line at *pos (CR LF / LF): *ln; *pos moves on. false at the end. */
static bool glyphNextLine(const char **pos, gline_t *ln)
{
	const char *p = *pos;
	if (!*p) {
		return false;
	}
	size_t l = strcspn(p, "\n");
	*pos     = p + l + (p[l] == '\n');
	ln->p    = p;
	ln->len  = (l && p[l - 1] == '\r') ? l - 1 : l;
	return true;
}

/* ln (trimmed) is "[/name]". */
static bool glyphIsClose(const gline_t *ln, const char *name)
{
	const char *p = ln->p, *e = ln->p + ln->len;
	size_t      nl = strlen(name);
	while (p < e && (*p == ' ' || *p == '\t')) {
		p++;
	}
	while (e > p && (e[-1] == ' ' || e[-1] == '\t')) {
		e--;
	}
	return (size_t)(e - p) == nl + 3 && p[0] == '[' && p[1] == '/' && e[-1] == ']' &&
	       strncasecmp(p + 2, name, nl) == 0;
}

/* One body line of type ('t' 'g' 'u') -> out (markers, SGR). NULL or an error. */
static const char *glyphShowLine(const gline_t *ln, char type, char *out, size_t n)
{
	char in[GLYPH_LINE_MAX + 1];
	snprintf(in, sizeof(in), "%.*s", (int)ln->len, ln->p);
	return type == 't' ? ansiUnescape(in, out, n) : type == 'g' ? ansiPrintg(in, out, n, true) : ansiUtf8Shapes(in, out, n);
}

/* name in the space separated list */
static bool glyphListHas(const char *list, const char *name, size_t nl)
{
	for (const char *p = list; p && *p; p += strcspn(p, " "), p += (*p == ' ')) {
		if (strcspn(p, " ") == nl && strncasecmp(p, name, nl) == 0) {
			return true;
		}
	}
	return false;
}

static const char *glyphShowCmd(const char *file, const char *name, cmdReply_t reply)
{
	static char msg[128];
	char        fname[40];
	size_t      l = strlen(file);
	if (l == 0 || l > 32 || strpbrk(file, "/\\:")) {
		return "bad file name";
	}
	bool ext = l > 4 && !strcasecmp(file + l - 4, ".gfx");
	snprintf(fname, sizeof(fname), "%s%s", file, ext ? "" : ".gfx");
	const char *err;
	char       *buf = glyphReadFile(GLYPH_IMG_DIR, fname, GLYPH_IMG_MAX, &err);
	if (!buf) {
		return err;
	}

	char       *list = malloc(strlen(buf) + 2);	/* names: shorter than the file */
	char        open[GLYPH_SEC_MAX + 1] = "", type = 0, foundType = 0;
	int         line = 0, openLine = 0, foundLine = 0;
	const char *found = NULL, *pos = buf, *body = NULL;
	gline_t     ln;
	err = list ? NULL : "out of memory";
	if (list) {
		list[0] = '\0';
	}
	while (!err && glyphNextLine(&pos, &ln)) {
		const char *lstart = ln.p;
		line++;
		bool high = false, ctrl = false;
		for (size_t i = 0; i < ln.len; i++) {
			unsigned char c = (unsigned char)ln.p[i];
			high |= (c >= 0x80);
			ctrl |= (c < ' ' && c != '\t');
		}
		if (ln.len > GLYPH_LINE_MAX || ctrl) {
			snprintf(msg, sizeof(msg), "line %d: %s", line, ctrl ? "control character" : "too long (max 200)");
			err = msg;
		} else if (open[0]) {
			if (glyphIsClose(&ln, open)) {
				if (name && !found && !strcasecmp(open, name)) {
					found     = body;
					foundType = type;
					foundLine = openLine;
					*(char *)lstart = '\0';		/* the section ends here */
				}
				open[0] = '\0';
			} else if (high && type != 'u') {
				snprintf(msg, sizeof(msg), "line %d: not ASCII (only in utf8 sections)", line);
				err = msg;
			}
		} else if (high) {
			snprintf(msg, sizeof(msg), "line %d: not ASCII (only in utf8 sections)", line);
			err = msg;
		} else {
			const char *p = ln.p, *e = ln.p + ln.len;
			while (p < e && (*p == ' ' || *p == '\t')) {
				p++;
			}
			while (e > p && (e[-1] == ' ' || e[-1] == '\t')) {
				e--;
			}
			if (p == e || *p == '#') {
				continue;
			}
			/* [type|name] */
			const char *bar = memchr(p, '|', e - p);
			size_t      tl  = bar ? (size_t)(bar - p - 1) : 0;
			size_t      nl  = bar ? (size_t)(e - bar - 2) : 0;
			bool        ok  = *p == '[' && e[-1] == ']' && bar && nl >= 1 && nl <= GLYPH_SEC_MAX;
			for (size_t i = 0; ok && i < nl; i++) {
				char c = bar[1 + i];
				ok = isalnum((unsigned char)c) || c == '_' || c == '-';
			}
			type = !ok ? 0 : (tl == 3 && !strncasecmp(p + 1, "txt", 3)) ? 't' : (tl == 3 && !strncasecmp(p + 1, "gfx", 3)) ? 'g'
			     : (tl == 4 && !strncasecmp(p + 1, "utf8", 4)) ? 'u' : 0;
			if (!type) {
				snprintf(msg, sizeof(msg), "line %d: expected [txt|gfx|utf8|name], # comment or a blank line", line);
				err = msg;
				continue;
			}
			snprintf(open, sizeof(open), "%.*s", (int)nl, bar + 1);
			openLine = line;
			body     = pos;
			if (!glyphListHas(list, open, nl)) {
				size_t ll = strlen(list);
				snprintf(list + ll, nl + 2, "%s%s", ll ? " " : "", open);
			}
		}
	}
	if (!err && open[0]) {
		snprintf(msg, sizeof(msg), "line %d: [/%s] missing", openLine, open);
		err = msg;
	}
	if (!err && name && !found) {
		snprintf(msg, sizeof(msg), "no section %.40s", name);
		err = msg;
	}
	if (!err && !name) {
		strcat(list, "\n");
		reply(list);
	}
	if (!err && name) {
		static EXT_RAM_BSS_ATTR char o[GLYPH_LINE_MAX * 4 + 2], f[GLYPH_LINE_MAX * 8];
		for (int pass = 0; pass < 2 && !err; pass++) {	/* check every line, then show */
			pos = found;
			for (int n = foundLine + 1; !err && glyphNextLine(&pos, &ln); n++) {
				const char *e = glyphShowLine(&ln, foundType, o, sizeof(o) - 1);
				if (e) {
					snprintf(msg, sizeof(msg), "line %d: %.100s", n, e);
					err = msg;
				} else if (pass) {
					strcat(o, "\n");
					ansiFrame(o, ANSI_NONE, ANSI_NONE, f, sizeof(f));
					reply(f);
				}
			}
		}
	}
	free(list);
	free(buf);
	return err;
}

/* name is a built-in (ascii dec utf8) or a table of the loaded file: NULL, else
 * the error (file not found / no table). Reads the card: call without s_lock. */
static const char *glyphExists(const char *name)
{
	static char msg[96];
	char        file[sizeof(s_file)];
	if (!strcasecmp(name, "ascii") || !strcasecmp(name, "dec") || !strcasecmp(name, "utf8")) {
		return NULL;
	}
	xSemaphoreTake(s_lock, portMAX_DELAY);
	snprintf(file, sizeof(file), "%s", s_file);
	xSemaphoreGive(s_lock);
	const char *err;
	const char *body;
	char       *buf = glyphReadFile(GLYPH_DIR, file, GLYPH_FILE_MAX, &err);
	if (!buf) {
		return err;
	}
	bool ok = glyphFind(buf, name, 0, &body);
	free(buf);
	if (!ok) {
		snprintf(msg, sizeof(msg), "no table %s in /sys/%s", name, file);
		return msg;
	}
	return NULL;
}

/* GFX [UART|USB|TELNET|BLE name | MODE name | LOAD [file]] */
static const char *glyphCmd(int argc, char *argv[], cmdReply_t reply)
{
	if (argc == 0) {
		char line[200];
		int  n = 0;
		xSemaphoreTake(s_lock, portMAX_DELAY);
		for (int i = 0; i < GLYPH_UIS; i++) {
			n += snprintf(line + n, sizeof(line) - n, "%s%s:%s", i ? " " : "", s_uis[i].name, glyphNameFor(s_uis[i].ui));
		}
		xSemaphoreGive(s_lock);
		snprintf(line + n, sizeof(line) - n, "\n");
		reply(line);
		return NULL;
	}
	if (!strcasecmp(argv[0], "LOAD") && argc <= 2) {
		return glyphLoadCmd(argc == 2 ? argv[1] : GLYPH_DEF_FILE, reply);
	}
	if (!strcasecmp(argv[0], "SHOW") && argc >= 2) {
		return glyphShowCmd(argv[1], argc == 3 ? argv[2] : NULL, reply);
	}
	if (argc != 2) {
		return "usage: GFX [UART|USB|TELNET|BLE name | MODE name | LOAD [file] | SHOW file [name]]";
	}
	if (!glyphNameOk(argv[1])) {
		return "name must be ascii | dec | utf8 | utf8:variant (max 26)";
	}
	const char *nx = glyphExists(argv[1]);
	if (nx) {
		return nx;
	}
	if (!strcasecmp(argv[0], "MODE")) {
		xSemaphoreTake(s_lock, portMAX_DELAY);
		snprintf(s_mode, sizeof(s_mode), "%s", argv[1]);
		s_modeUi = uiActive();
		s_gen++;
		xSemaphoreGive(s_lock);
		return NULL;
	}
	for (int i = 0; i < GLYPH_UIS; i++) {
		if (s_uis[i].key && !strcasecmp(argv[0], s_uis[i].name)) {
			const char *k[] = { s_uis[i].key }, *v[] = { argv[1] };
			const char *e   = nvSetMany(1, k, v, NULL);
			xSemaphoreTake(s_lock, portMAX_DELAY);
			s_gen++;
			xSemaphoreGive(s_lock);
			return e;
		}
	}
	return "usage: GFX [UART|USB|TELNET|BLE name | MODE name | LOAD [file] | SHOW file [name]]";
}
