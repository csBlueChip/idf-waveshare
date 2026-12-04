#include "cmd.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "esp_attr.h"

typedef struct {
	const char   *name;
	int           minArgs;
	int           maxArgs;
	cmdHandler_t  handler;
	cmdRawHandler_t raw;		/* set for raw commands (handler unused) */
	const char   *help;
	cmdGroup_t    group;
} cmdEntry_t;

static const char *const s_groupNames[CMD_GROUPS] = {
	"SYSTEM", "CONSOLE", "OUTPUT", "FILE", "SCREEN", "DRAW", "TEXTBOX", "SENSORS", "HARDWARE", "SCRIPTS",
};

static EXT_RAM_BSS_ATTR cmdEntry_t s_cmds[CMD_MAX_COMMANDS];
static int        s_cmdCount;
static volatile bool s_disabled;
static cmdPostHook_t s_postHook;
static cmdLockFn_t   s_groupLock[CMD_GROUPS];
static volatile cmdGate_t s_gate;

static const char *cmdHelp(int argc, char *argv[], cmdReply_t reply);

/* ================= Public API ================= */

esp_err_t cmdInit(void)
{
	s_cmdCount = 0;
	return cmdRegister("HELP", CMD_G_SYSTEM, 0, 1, cmdHelp,
	                   "HELP - list groups\n"
	                   "HELP group - that group's commands\n"
	                   "HELP command - that command's forms");
}

esp_err_t cmdRegister(const char *name, cmdGroup_t group, int minArgs, int maxArgs,
                      cmdHandler_t handler, const char *help)
{
	if (!name || !handler || minArgs < 0 || maxArgs < minArgs || maxArgs > CMD_MAX_ARGS ||
	    (unsigned)group >= CMD_GROUPS) {
		return ESP_ERR_INVALID_ARG;
	}
	if (s_cmdCount >= CMD_MAX_COMMANDS) {
		return ESP_ERR_NO_MEM;
	}
	for (int i = 0; i < s_cmdCount; i++) {
		if (strcasecmp(s_cmds[i].name, name) == 0) {
			return ESP_ERR_INVALID_STATE;   /* duplicate */
		}
	}

	s_cmds[s_cmdCount++] = (cmdEntry_t) {
		.name = name, .minArgs = minArgs, .maxArgs = maxArgs,
		.handler = handler, .help = help ? help : name, .group = group,
	};
	return ESP_OK;
}

esp_err_t cmdRegisterRaw(const char *name, cmdGroup_t group, cmdRawHandler_t handler, const char *help)
{
	if (!name || !handler || (unsigned)group >= CMD_GROUPS) {
		return ESP_ERR_INVALID_ARG;
	}
	if (s_cmdCount >= CMD_MAX_COMMANDS) {
		return ESP_ERR_NO_MEM;
	}
	for (int i = 0; i < s_cmdCount; i++) {
		if (strcasecmp(s_cmds[i].name, name) == 0) {
			return ESP_ERR_INVALID_STATE;
		}
	}

	s_cmds[s_cmdCount++] = (cmdEntry_t) {
		.name = name, .raw = handler, .help = help ? help : name, .group = group,
	};
	return ESP_OK;
}

int cmdCount(void)
{
	return s_cmdCount;
}

const char *cmdName(int i)
{
	return (i >= 0 && i < s_cmdCount) ? s_cmds[i].name : NULL;
}

void cmdSetGroupLock(cmdGroup_t g, cmdLockFn_t fn)
{
	if ((unsigned)g < CMD_GROUPS) {
		s_groupLock[g] = fn;
	}
}

void cmdSetGate(cmdGate_t gate)
{
	s_gate = gate;
}

esp_err_t cmdSetPostHook(cmdPostHook_t hook)
{
	s_postHook = hook;
	return ESP_OK;
}

void cmdDisable(void)
{
	s_disabled = true;
}

bool cmdExists(const char *name)
{
	for (int i = 0; i < s_cmdCount; i++) {
		if (strcasecmp(s_cmds[i].name, name) == 0) {
			return true;
		}
	}
	return false;
}

void cmdExecute(const char *line, cmdReply_t reply)
{
	if (s_disabled) {
		reply("ERR commands disabled\n");
		return;
	}

	char clean[CMD_LINE_MAX + 1];
	char buf[CMD_LINE_MAX + 1];
	char out[CMD_LINE_MAX + 32];

	/* strip comment: '#' to end of line, except an escaped "\#" or a '#'
	 * inside quotes ("..." / '...', as in scripts); backslash pairs are
	 * skipped as a unit so "\\#" is a backslash then a comment */
	size_t n = 0;
	char   q = 0;				/* open quote */
	for (const char *p = line; *p && n < sizeof(clean) - 1; p++) {
		if (!q && *p == '#') {
			break;
		}
		if (*p == '"' || *p == '\'') {
			q = !q ? *p : (q == *p ? 0 : q);
		}
		clean[n++] = *p;
		if (*p == '\\' && p[1] && n < sizeof(clean) - 1) {
			clean[n++] = *++p;
		}
	}
	while (n > 0 && (clean[n - 1] == ' ' || clean[n - 1] == '\t')) {
		n--;					/* trailing blanks before the comment */
	}
	clean[n] = '\0';
	line = clean;				/* everything below sees the stripped line */

	strlcpy(buf, line, sizeof(buf));        /* tokenise a copy, keep original for "unknown" */

	char *argv[CMD_MAX_ARGS + 2];           /* name + args + 1 to detect overflow */
	int   argc = 0;
	char *save = NULL;

	for (char *tok = strtok_r(buf, " \t", &save);
	     tok != NULL && argc < CMD_MAX_ARGS + 2;
	     tok = strtok_r(NULL, " \t", &save)) {
		argv[argc++] = tok;
	}

	if (argc == 0) {
		return;                              /* empty or comment-only line: silent */
	}

	cmdGate_t gate = s_gate;
	const char *refused = gate ? gate(argc, argv) : NULL;
	if (refused) {
		snprintf(out, sizeof(out), "ERR %s\n", refused);
		reply(out);
		return;
	}

	for (int i = 0; i < s_cmdCount; i++) {
		const cmdEntry_t *c = &s_cmds[i];
		if (strcasecmp(c->name, argv[0]) != 0) {
			continue;
		}

		const char  *err;
		cmdLockFn_t  lock = s_groupLock[c->group];	/* its resource: one at a time */
		if (lock) {
			lock(true);
		}
		if (c->raw) {
			/* rest of the original line after the name and ONE separator
			 * (further spaces are kept: PRINT  x prints " x") */
			const char *p = line;
			while (*p == ' ' || *p == '\t') p++;
			while (*p && *p != ' ' && *p != '\t') p++;
			if (*p) p++;
			err = c->raw(p, reply);
		} else {
			int nArgs = argc - 1;
			if (nArgs < c->minArgs || nArgs > c->maxArgs) {
				int o = snprintf(out, sizeof(out), "ERR usage: ");
				for (const char *h = c->help; *h && o < (int)sizeof(out);) {	/* the forms */
					size_t l = strcspn(h, "\n");
					const char *s = strstr(h, " - ");
					size_t fl = (s && (size_t)(s - h) < l) ? (size_t)(s - h) : l;
					o += snprintf(out + o, sizeof(out) - o, "%s%.*s", h == c->help ? "" : " | ", (int)fl, h);
					h += l + (h[l] == '\n');
				}
				if (o < (int)sizeof(out)) {
					snprintf(out + o, sizeof(out) - o, "\n");
				} else {
					snprintf(out, sizeof(out), "ERR usage: see HELP %s\n", c->name);	/* too many forms */
				}
				if (lock) {
					lock(false);
				}
				reply(out);
				return;
			}
			err = c->handler(nArgs, &argv[1], reply);
		}
		if (s_postHook) {
			s_postHook();			/* e.g. push screen changes before replying */
		}
		if (lock) {
			lock(false);
		}
		if (err) {
			snprintf(out, sizeof(out), "ERR %s\n", err);
			reply(out);
		} else {
			reply("OK\n");
		}
		return;
	}

	snprintf(out, sizeof(out), "ERR unknown |%s|\n", line);
	reply(out);
}

bool cmdParseU8(const char *str, uint8_t *out)
{
	if (!str || !*str) {
		return false;
	}

	unsigned v = 0;
	for (const char *p = str; *p; p++) {
		if (*p < '0' || *p > '9') {
			return false;
		}
		v = v * 10 + (unsigned)(*p - '0');
		if (v > 255) {
			return false;
		}
	}
	*out = (uint8_t)v;
	return true;
}

/* "h,s,l" (after the '@'): h 0..359, s and l 0..100, whole decimals. */
static bool cmdParseHsl(const char *str, uint8_t rgb[3])
{
	static const int max[3] = { 359, 100, 100 };
	int         v[3];
	char        part[4];
	const char *p = str;
	for (int i = 0; i < 3; i++) {
		const char *e = (i < 2) ? strchr(p, ',') : p + strlen(p);
		if (!e || e - p < 1 || e - p > 3) {
			return false;
		}
		memcpy(part, p, e - p);
		part[e - p] = '\0';
		v[i] = 0;
		for (const char *d = part; *d; d++) {
			if (*d < '0' || *d > '9') {
				return false;
			}
			v[i] = v[i] * 10 + (*d - '0');
		}
		if (v[i] > max[i]) {
			return false;
		}
		p = e + 1;
	}
	/* exact integer HSL -> RGB, values in units of 1/600000 (60 deg x 100 % x 100 %) */
	int32_t c = (100 - abs(2 * v[2] - 100)) * v[1] * 60;	/* chroma */
	int32_t t = v[0] % 120;
	int32_t x = c * (60 - abs(t - 60)) / 60;		/* exact: c is a multiple of 60 */
	int32_t m = v[2] * 6000 - c / 2;
	int32_t f[3];
	switch (v[0] / 60) {
	case 0:  f[0] = c; f[1] = x; f[2] = 0; break;
	case 1:  f[0] = x; f[1] = c; f[2] = 0; break;
	case 2:  f[0] = 0; f[1] = c; f[2] = x; break;
	case 3:  f[0] = 0; f[1] = x; f[2] = c; break;
	case 4:  f[0] = x; f[1] = 0; f[2] = c; break;
	default: f[0] = c; f[1] = 0; f[2] = x; break;
	}
	for (int i = 0; i < 3; i++) {
		rgb[i] = (uint8_t)(((f[i] + m) * 255 + 300000) / 600000);	/* nearest, .5 up */
	}
	return true;
}

bool cmdParseColour(const char *str, uint8_t rgb[3])
{
	if (!str) {
		return false;
	}
	if (str[0] == '0' && str[1] == '\0') {			/* 0 = black */
		rgb[0] = rgb[1] = rgb[2] = 0;
		return true;
	}
	if (str[0] == '@') {					/* @h,s,l */
		return cmdParseHsl(str + 1, rgb);
	}
	if (!strchr(str, ',')) {				/* RRGGBB */
		if (strlen(str) != 6) {
			return false;
		}
		for (int i = 0; i < 3; i++) {
			unsigned v = 0;
			for (int k = 0; k < 2; k++) {
				char c = str[i * 2 + k];
				int  d = (c >= '0' && c <= '9') ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 :
				         (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
				if (d < 0) {
					return false;
				}
				v = v * 16 + (unsigned)d;
			}
			rgb[i] = (uint8_t)v;
		}
		return true;
	}
	char        part[4];
	const char *p = str;
	for (int i = 0; i < 3; i++) {				/* r,g,b */
		const char *e = (i < 2) ? strchr(p, ',') : p + strlen(p);
		if (!e || e - p < 1 || e - p > 3) {
			return false;
		}
		memcpy(part, p, e - p);
		part[e - p] = '\0';
		if (!cmdParseU8(part, &rgb[i])) {
			return false;
		}
		p = e + 1;
	}
	return true;
}

bool cmdParseInt(const char *str, int min, int max, int *out)
{
	if (!str) {
		return false;
	}

	bool neg = (*str == '-');
	const char *p = neg ? str + 1 : str;
	if (!*p) {
		return false;
	}

	long v = 0;
	for (; *p; p++) {
		if (*p < '0' || *p > '9') {
			return false;
		}
		v = v * 10 + (*p - '0');
		if (v > 1000000L) {
			return false;		/* far outside any sane range; stop before overflow */
		}
	}
	if (neg) {
		v = -v;
	}
	if (v < min || v > max) {
		return false;
	}
	*out = (int)v;
	return true;
}

/* ================= Built-ins ================= */

/* HELP colours (ANSI SGR; the UI strips them where <dev>.ansi.ui is 0) */
#define CMD_C_GROUP	"\x1b[93m"	/* \ily */
#define CMD_C_CMD	"\x1b[92m"	/* \ilg */
#define CMD_C_KEY	"\x1b[96m"	/* \ilc */
#define CMD_C_ARG	"\x1b[95m"	/* \ilm */
#define CMD_C_OFF	"\x1b[39m\x1b[49m"	/* \ip */

/* A keyword: capitals and '|' only, at least one capital. */
static bool cmdIsKeyword(const char *w, size_t l)
{
	bool cap = false;
	for (size_t i = 0; i < l; i++) {
		if (w[i] >= 'A' && w[i] <= 'Z') {
			cap = true;
		} else if (w[i] != '|') {
			return false;
		}
	}
	return cap;
}

/* One help line "form - text", coloured, to reply. */
static void cmdHelpLine(const char *line, size_t len, cmdReply_t reply)
{
	char        out[320];
	size_t      o    = 0;
	const char *end  = line + len;
	const char *sep  = NULL;
	for (const char *p = line; p + 3 <= end; p++) {
		if (p[0] == ' ' && p[1] == '-' && p[2] == ' ') {
			sep = p;
			break;
		}
	}
	const char *fe   = sep ? sep : end;
	int         word = 0, depth = 0;
	bool        key  = false;			/* the first keyword is done */
	const char *last = NULL;			/* colour in force */
	for (const char *p = line; p < fe && o + 16 < sizeof(out);) {
		if (*p == ' ') {
			out[o++] = *p++;
			continue;
		}
		size_t      wl = strcspn(p, " ");
		if (p + wl > fe) {
			wl = fe - p;
		}
		const char *c;
		if (word == 0) {
			c = CMD_C_CMD;
		} else if (!key && depth == 0 && *p != '[' && cmdIsKeyword(p, wl)) {
			c   = CMD_C_KEY;
			key = true;
		} else {
			c = CMD_C_ARG;
		}
		for (size_t i = 0; i < wl; i++) {
			depth += (p[i] == '[') - (p[i] == ']');
		}
		o += snprintf(out + o, sizeof(out) - o, "%s%.*s", c == last ? "" : c, (int)wl, p);
		last = c;
		p += wl;
		word++;
	}
	if (o >= sizeof(out)) {
		o = sizeof(out) - 1;
	}
	if (sep) {
		o += snprintf(out + o, sizeof(out) - o, "%s%.*s\n", CMD_C_OFF, (int)(end - sep), sep);
	} else {
		o += snprintf(out + o, sizeof(out) - o, "%s\n", CMD_C_OFF);
	}
	reply(out);
}

/* Every line of command i's help. */
static void cmdHelpCmd(int i, cmdReply_t reply)
{
	for (const char *p = s_cmds[i].help; *p;) {
		size_t l = strcspn(p, "\n");
		cmdHelpLine(p, l, reply);
		p += l + (p[l] == '\n');
	}
}

static int cmdByName(const void *a, const void *b)
{
	return strcasecmp(s_cmds[*(const int *)a].name, s_cmds[*(const int *)b].name);
}

/* The commands of group g, A-Z: indexes into idx; returns the count. */
static int cmdOfGroup(int g, int *idx)
{
	int n = 0;
	for (int i = 0; i < s_cmdCount; i++) {
		if (s_cmds[i].group == (cmdGroup_t)g) {
			idx[n++] = i;
		}
	}
	qsort(idx, n, sizeof(int), cmdByName);
	return n;
}

/* HELP: the groups; HELP group: its commands' forms; HELP command: its forms. */
static const char *cmdHelp(int argc, char *argv[], cmdReply_t reply)
{
	static char err[64];
	int         idx[CMD_MAX_COMMANDS];
	if (argc == 0) {
		for (int g = 0; g < CMD_GROUPS; g++) {
			char line[400];
			int  n = cmdOfGroup(g, idx);
			int  o = snprintf(line, sizeof(line), CMD_C_GROUP "%s " CMD_C_OFF ": " CMD_C_CMD, s_groupNames[g]);
			for (int k = 0; k < n && o < (int)sizeof(line); k++) {
				o += snprintf(line + o, sizeof(line) - o, "%s%s", k ? " " : "", s_cmds[idx[k]].name);
			}
			if (o < (int)sizeof(line)) {
				snprintf(line + o, sizeof(line) - o, CMD_C_OFF "\n");
			}
			reply(line);
		}
		return NULL;
	}
	for (int g = 0; g < CMD_GROUPS; g++) {
		if (strcasecmp(argv[0], s_groupNames[g]) == 0) {
			int n = cmdOfGroup(g, idx);
			for (int k = 0; k < n; k++) {
				cmdHelpCmd(idx[k], reply);
			}
			return NULL;
		}
	}
	for (int i = 0; i < s_cmdCount; i++) {
		if (strcasecmp(argv[0], s_cmds[i].name) == 0) {
			cmdHelpCmd(i, reply);
			return NULL;
		}
	}
	snprintf(err, sizeof(err), "no command or group %.32s", argv[0]);
	return err;
}
