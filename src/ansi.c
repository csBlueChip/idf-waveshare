#include "ansi.h"
#include <stdio.h>
#include <string.h>

/* SGR for an ink / paper value (0..7, 90..97, 8 = default) */
static void sgrInk(int c, char *o)
{
	snprintf(o, ANSI_SEQ_MAX, "\x1b[%dm", c == ANSI_NONE ? 39 : c < 8 ? 30 + c : c);
}

static void sgrPaper(int c, char *o)
{
	snprintf(o, ANSI_SEQ_MAX, "\x1b[%dm", c == ANSI_NONE ? 49 : c < 8 ? 40 + c : c + 10);
}

/* one colour character: 0..8 or k r g y b m c w d -> 0..8; -1 = none */
static int colourOf(char ch)
{
	static const char letters[] = "krgybmcwd";
	const char *l = (ch != '\0') ? strchr(letters, ch) : NULL;
	if (ch >= '0' && ch <= '8') {
		return ch - '0';
	}
	return l ? (int)(l - letters) : -1;
}

/* [9|l] colour at s: value (0..8, 90..97) and *used chars; -1 = bad */
static int colourAt(const char *s, int *used)
{
	if (s[0] == '9' || s[0] == 'l') {		/* light (bright) */
		int c = colourOf(s[1]);
		*used = 2;
		return (c >= 0 && c <= 7) ? 90 + c : -1;
	}
	*used = 1;
	return colourOf(s[0]);
}

int ansiEscape(const char *p, char *out)
{
	bool paper = (p[0] == 'p');
	if (p[0] != 'i' && !paper) {
		return 0;
	}
	if (!paper && p[1] == 'p') {			/* \ip: both back */
		sgrInk(ANSI_NONE, out);
		sgrPaper(ANSI_NONE, out + strlen(out));
		return 2;
	}
	int used, c = colourAt(p + 1, &used);
	if (c < 0) {
		return -1;
	}
	(paper ? sgrPaper : sgrInk)(c, out);
	return 1 + used;
}

bool ansiParseColour(const char *w, int *c)
{
	int used, v = colourAt(w, &used);
	if (v < 0 || w[used] != '\0') {
		return false;
	}
	*c = v;
	return true;
}

typedef struct {
	char  *out;
	size_t n, len;
} sink_t;

static void put(sink_t *k, const char *s, size_t l)
{
	for (size_t i = 0; i < l; i++, k->len++) {
		if (k->n && k->len + 1 < k->n) {
			k->out[k->len] = s[i];
		}
	}
}

static void puts0(sink_t *k, const char *s)
{
	put(k, s, strlen(s));
}

size_t ansiFrame(const char *in, int ink, int paper, char *out, size_t n)
{
	sink_t k = { out, n, 0 };
	char   ci[ANSI_SEQ_MAX], cp[ANSI_SEQ_MAX];
	bool   set = (ink != ANSI_NONE || paper != ANSI_NONE);

	sgrInk(ink, ci);
	sgrPaper(paper, cp);
	for (const char *p = in; *p;) {
		size_t l   = strcspn(p, "\n");
		bool   col = set || memchr(p, ANSI_ESC, l) != NULL;
		if (col) {
			if (ink != ANSI_NONE) {
				puts0(&k, ci);
			}
			if (paper != ANSI_NONE) {
				puts0(&k, cp);
			}
		}
		for (size_t i = 0; i < l; i++) {
			if (p[i] == ANSI_ESC && l - i >= 5 && strncmp(p + i, "\x1b[39m", 5) == 0) {
				puts0(&k, ci);			/* \i8: the script's INK */
				i += 4;
			} else if (p[i] == ANSI_ESC && l - i >= 5 && strncmp(p + i, "\x1b[49m", 5) == 0) {
				puts0(&k, cp);			/* \p8: the script's PAPER */
				i += 4;
			} else {
				put(&k, p + i, 1);
			}
		}
		if (col) {
			puts0(&k, ci);				/* escapes end with the line */
			puts0(&k, cp);
			if (paper != ANSI_NONE) {
				puts0(&k, "\x1b[K");		/* rest of the line in the paper */
			}
			puts0(&k, "\x1b[0m");
		}
		p += l;
		if (*p == '\n') {
			put(&k, "\n", 1);
			p++;
		}
	}
	if (n) {
		out[k.len < n ? k.len : n - 1] = '\0';
	}
	return k.len;
}

size_t ansiStrip(char *s)
{
	char *o = s;
	for (const char *p = s; *p;) {
		if (p[0] == ANSI_ESC && p[1] == '[') {
			const char *q = p + 2;
			while (*q && !((*q >= 'A' && *q <= 'Z') || (*q >= 'a' && *q <= 'z'))) {
				q++;
			}
			p = *q ? q + 1 : q;
		} else {
			*o++ = *p++;
		}
	}
	*o = '\0';
	return (size_t)(o - s);
}

bool ansiHas(const char *s)
{
	return strchr(s, ANSI_ESC) != NULL;
}

/* ================= Glyph codes ================= */

static const unsigned char s_glyphMark[ANSI_GLYPHS] = {	/* control bytes: no TAB LF CR ESC */
	0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15,
};
static const char s_glyphAscii[ANSI_GLYPHS + 1] = ",+.+++`+'-|#<>^v";

char ansiGlyphMark(char c)
{
	const char *p = (c != '\0') ? strchr(ANSI_GLYPH_CODES, c) : NULL;
	return p ? (char)s_glyphMark[p - ANSI_GLYPH_CODES] : 0;
}

int ansiGlyphIndex(unsigned char b)
{
	for (int i = 0; i < ANSI_GLYPHS; i++) {
		if (s_glyphMark[i] == b) {
			return i;
		}
	}
	return -1;
}

char ansiGlyphAscii(int i)
{
	return (i >= 0 && i < ANSI_GLYPHS) ? s_glyphAscii[i] : '?';
}

bool ansiGlyphHas(const char *s)
{
	for (; *s; s++) {
		if (ansiGlyphIndex((unsigned char)*s) >= 0) {
			return true;
		}
	}
	return false;
}

void ansiGlyphPlain(char *s)
{
	for (; *s; s++) {
		int i = ansiGlyphIndex((unsigned char)*s);
		if (i >= 0) {
			*s = s_glyphAscii[i];
		}
	}
}

/* ---- text with escapes -> markers / SGR ---- */

typedef struct {
	char  *out;
	size_t n, o;
	bool   full;
} tsink_t;

static void tput(tsink_t *k, const char *s, size_t l)
{
	if (k->o + l + 1 > k->n) {
		k->full = true;
		return;
	}
	memcpy(k->out + k->o, s, l);
	k->o += l;
}

static const char *tend(tsink_t *k)
{
	if (k->n) {
		k->out[k->o < k->n ? k->o : k->n - 1] = '\0';
	}
	return k->full ? "text too long" : NULL;
}

/* \i.. / \p.. at p (just after the backslash) -> SGR into k; chars used or -1. */
static int tcolour(tsink_t *k, const char *p, const char **err)
{
	static char msg[96];
	char        sgr[ANSI_SEQ_MAX];
	int         u = ansiEscape(p, sgr);
	if (u < 0) {
		int l = (int)strcspn(p, " \t");
		snprintf(msg, sizeof(msg), "bad colour escape \\%.*s (\\iN \\ilN \\pN \\plN \\ip; N 0..8 krgybmcwd)", l < 3 ? l : 3, p);
		*err = msg;
		return -1;
	}
	tput(k, sgr, strlen(sgr));
	return u;
}

const char *ansiPrintg(const char *in, char *out, size_t n, bool esc)
{
	tsink_t     k   = { out, n, 0, false };
	const char *err = NULL;
	for (const char *p = in; *p && !k.full; p++) {
		char c = *p;
		if (esc && c == '\\' && (p[1] == 'i' || p[1] == 'p')) {
			int u = tcolour(&k, p + 1, &err);
			if (u < 0) {
				return err;
			}
			p += u;
			continue;
		}
		if (esc && c == '\\' && p[1]) {
			c = (p[1] == 'n') ? '\n' : p[1];	/* \n new line; \x = x literally */
			p++;
		} else if (ansiGlyphMark(c)) {
			c = ansiGlyphMark(c);
		}
		tput(&k, &c, 1);
	}
	return tend(&k);
}

const char *ansiUnescape(const char *in, char *out, size_t n)
{
	static char msg[96];
	tsink_t     k   = { out, n, 0, false };
	const char *err = NULL;
	for (const char *p = in; *p && !k.full; p++) {
		if (p[0] == '\\' && p[1] == 'n') {
			tput(&k, "\n", 1);
			p++;
		} else if (p[0] == '\\' && (p[1] == '\\' || p[1] == '#' || p[1] == '$')) {
			tput(&k, p + 1, 1);
			p++;
		} else if (p[0] == '\\' && p[1] >= '1' && p[1] <= '9') {
			p++;					/* font: TEXT only */
		} else if (p[0] == '\\' && p[1] == 'g') {
			char m = ansiGlyphMark(p[2]);		/* \gX: glyph X */
			if (!m) {
				snprintf(msg, sizeof(msg), "bad glyph escape \\g%.1s (\\g + 7 8 9 4 5 6 1 2 3 - | # < > ^ v)", p + 2);
				return msg;
			}
			tput(&k, &m, 1);
			p += 2;
		} else if (p[0] == '\\' && (p[1] == 'i' || p[1] == 'p')) {
			int u = tcolour(&k, p + 1, &err);
			if (u < 0) {
				return err;
			}
			p += u;
		} else {
			tput(&k, p, 1);
		}
	}
	return tend(&k);
}

/* Box drawing U+2500..257F by shape: the code character, ' ' = none. */
static const char s_box[129] =
	"--||--||--||77779999111133334444"
	"44446666666688888888222222225555"
	"555555555555--||-|77799911133344"
	"46668882225557931           -|-|";
static const struct { unsigned short cp; char code; } s_shapes[] = {
	{ 0x2190, '<' }, { 0x2191, '^' }, { 0x2192, '>' }, { 0x2193, 'v' },
	{ 0x2591, '#' }, { 0x2592, '#' }, { 0x2593, '#' },
	{ 0x25B2, '^' }, { 0x25B6, '>' }, { 0x25BA, '>' }, { 0x25BC, 'v' }, { 0x25C0, '<' }, { 0x25C4, '<' },
	{ 0x27A1, '>' }, { 0x2B05, '<' }, { 0x2B06, '^' }, { 0x2B07, 'v' },
};

/* Code character of code point cp, 0 = none. */
static char shapeOf(unsigned cp)
{
	if (cp >= 0x2500 && cp < 0x2580) {
		char c = s_box[cp - 0x2500];
		return c == ' ' ? 0 : c;
	}
	for (size_t i = 0; i < sizeof(s_shapes) / sizeof(s_shapes[0]); i++) {
		if (s_shapes[i].cp == cp) {
			return s_shapes[i].code;
		}
	}
	return 0;
}

const char *ansiUtf8Shapes(const char *in, char *out, size_t n)
{
	tsink_t     k   = { out, n, 0, false };
	const char *err = NULL;
	for (const unsigned char *p = (const unsigned char *)in; *p && !k.full;) {
		if (p[0] == '\\' && (p[1] == 'i' || p[1] == 'p')) {
			int u = tcolour(&k, (const char *)p + 1, &err);
			if (u < 0) {
				return err;
			}
			p += 1 + u;
			continue;
		}
		if (p[0] == '\\' && p[1] == '\\') {
			tput(&k, "\\", 1);
			p += 2;
			continue;
		}
		if (*p < 0x80) {
			tput(&k, (const char *)p, 1);
			p++;
			continue;
		}
		/* one UTF-8 sequence -> its code point (bad sequence: one byte) */
		int      len = (*p >= 0xF0) ? 4 : (*p >= 0xE0) ? 3 : (*p >= 0xC0) ? 2 : 1;
		unsigned cp  = (len == 4) ? (*p & 0x07u) : (len == 3) ? (*p & 0x0Fu) : (*p & 0x1Fu);
		for (int i = 1; i < len; i++) {
			if ((p[i] & 0xC0) != 0x80) {
				len = 1;
				break;
			}
			cp = (cp << 6) | (p[i] & 0x3Fu);
		}
		char c = (len > 1) ? shapeOf(cp) : 0;
		c = c ? ansiGlyphMark(c) : '?';
		tput(&k, &c, 1);
		p += len;
	}
	return tend(&k);
}

