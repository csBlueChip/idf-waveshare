#include "gameout.h"
#include "ansi.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
	char  *b;
	size_t n, cap;
	bool   dbl;			/* DOUBLE: every \ written twice */
	size_t ip;			/* n just after the last \ip (+1: none) */
} gbuf_t;

/* \ip: not again when nothing came after the last one (frame ends: 39 49 0) */
static void putIp(gbuf_t *o);

static void put(gbuf_t *o, const char *s, size_t l)
{
	for (size_t i = 0; i < l && o->b; i++) {
		int k = (o->dbl && s[i] == '\\') ? 2 : 1;
		if (o->n + k + 1 > o->cap) {
			size_t c = o->cap * 2 + 16;
			char  *b = realloc(o->b, c);
			if (!b) {
				free(o->b);
				o->b = NULL;
				return;
			}
			o->b   = b;
			o->cap = c;
		}
		while (k--) {
			o->b[o->n++] = s[i];
		}
	}
}

static void puts_(gbuf_t *o, const char *s)
{
	put(o, s, strlen(s));
}

static void putIp(gbuf_t *o)
{
	if (o->n != o->ip) {
		puts_(o, "\\ip");
		o->ip = o->n;
	}
}

/* One SGR parameter as \i / \p codes (ipl: letters). */
static void sgrCode(gbuf_t *o, int v, bool ipl)
{
	static const char letters[] = "krgybmcw";
	char c[6];
	int  k = 0;
	bool paper = (v >= 40 && v <= 49) || (v >= 100 && v <= 107);
	int  base  = v >= 100 ? 100 : v >= 90 ? 90 : v >= 40 ? 40 : 30;
	int  n     = v - base;
	if (v == 0) {
		putIp(o);
		return;
	}
	if (v == 39 || v == 49) {
		puts_(o, v == 39 ? "\\id" : "\\pd");
		return;
	}
	if (!((v >= 30 && v <= 37) || (v >= 40 && v <= 47) || (v >= 90 && v <= 97) || (v >= 100 && v <= 107))) {
		return;						/* bold, underline ...: dropped */
	}
	c[k++] = '\\';
	c[k++] = paper ? 'p' : 'i';
	if (base >= 90) {
		c[k++] = ipl ? 'l' : '9';
	}
	c[k++] = ipl ? letters[n] : (char)('0' + n);
	put(o, c, k);
}

char *gameOutDec(const char *text)
{
	static const char dec[] = "lwktnumvjqxa";		/* glyph.c s_bDec, code order */
	if (!strstr(text, "\x1b(0")) {
		return NULL;
	}
	char *o = malloc(strlen(text) + 1), *w = o;
	if (!o) {
		return NULL;
	}
	bool on = false;
	for (const char *p = text; *p;) {
		if (p[0] == 0x1b && p[1] == '(' && p[2]) {	/* ESC ( x: charset */
			on = (p[2] == '0');
			p += 3;
			continue;
		}
		const char *d = on ? strchr(dec, *p) : NULL;
		*w++ = (d && *p) ? ansiGlyphMark(ANSI_GLYPH_CODES[d - dec]) : *p;
		p++;
	}
	*w = '\0';
	return o;
}

char *gameOutConv(const char *text, gameColour_t colour, gameGfx_t gfx, gameEsc_t esc)
{
	bool   codes = colour == GAME_COL_IPN || colour == GAME_COL_IPL || gfx == GAME_GFX_GC;
	gbuf_t o     = { malloc(strlen(text) + 16), 0, strlen(text) + 16, esc == GAME_ESC_DOUBLE, (size_t)-1 };
	const unsigned char *p = (const unsigned char *)text;
	while (*p && o.b) {
		int g = ansiGlyphIndex(*p);
		if (g >= 0) {
			char c[3] = { '\\', 'g', ANSI_GLYPH_CODES[g] };
			if (gfx == GAME_GFX_GC) {
				put(&o, c, 3);
			} else {
				c[0] = ansiGlyphAscii(g);
				put(&o, c, 1);
			}
			p++;
		} else if (*p == '\\') {
			put(&o, codes ? "\\\\" : "\\", codes ? 2 : 1);
			p++;
		} else if (*p == 0x1b) {
			const unsigned char *s = p++;
			if (*p == '[') {				/* CSI: params, final byte */
				p++;
				while (*p && (*p < 0x40 || *p > 0x7e)) {
					p++;
				}
				bool sgr = (*p == 'm');
				const unsigned char *pe = p;
				if (*p) {
					p++;
				}
				if (colour == GAME_COL_ANSI) {
					put(&o, (const char *)s, p - s);
				} else if (sgr && colour != GAME_COL_NONE) {
					const char *q = (const char *)s + 2;
					if (q == (const char *)pe) {
						sgrCode(&o, 0, false);	/* ESC[m = reset */
					}
					while (q < (const char *)pe) {
						char *e;
						int   v = (int)strtol(q, &e, 10);
						if (e == q) {			/* not a number: skip it */
							q++;
							continue;
						}
						q = e;
						if ((v == 38 || v == 48) && *q == ';') {	/* 256 / RGB colour: dropped */
							int k = strtol(q + 1, &e, 10) == 2 ? 4 : 2;
							while (k-- && *q == ';') {
								q++;
								strtol(q, &e, 10);
								q = e;
							}
							continue;
						}
						/* ink and paper back at once: \ip */
						if (v == 39 && q[0] == 'm' && p[0] == 0x1b && !strncmp((const char *)p, "\x1b[49m", 5)) {
							putIp(&o);
							p += 5;
						} else {
							sgrCode(&o, v, colour == GAME_COL_IPL);
						}
						if (*q == ';') {
							q++;
						}
					}
				}
			} else {					/* ESC [ints] final, e.g. ESC ( 0 */
				while (*p >= 0x20 && *p <= 0x2f) {
					p++;
				}
				if (*p) {
					p++;
				}
				if (colour == GAME_COL_ANSI) {
					put(&o, (const char *)s, p - s);
				}
			}
		} else {
			put(&o, (const char *)p, 1);
			p++;
		}
	}
	if (o.b) {
		o.b[o.n] = '\0';
	}
	return o.b;
}
