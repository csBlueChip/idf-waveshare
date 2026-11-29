/* PC test of glyph.c and the ansi.c text functions (run by tests/scrtest/run.sh
 * in a copy of the card: card/sys/graphics.cfg, card/images/ .gfx files). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ansi.h"
#include "cmd.h"
#include "glyph.h"

cmdHandler_t g_gfx;
const char  *g_nv = "ascii";

/* markers {X}, ESC <ESC>, other bytes >= 0x80 \xHH: the output stays ASCII */
static void show(const char *t)
{
	for (const unsigned char *p = (const unsigned char *)t; *p; p++) {
		int i = ansiGlyphIndex(*p);
		if (i >= 0) {
			printf("{%c}", ANSI_GLYPH_CODES[i]);
		} else if (*p == 0x1b) {
			printf("<ESC>");
		} else if (*p >= 0x80) {
			printf("\\x%02X", *p);
		} else {
			putchar(*p);
		}
	}
}

static void reply(const char *t)
{
	printf("> ");
	show(t);
}

static void gfx(const char *line)
{
	char  buf[200], *argv[8];
	int   argc = 0;
	snprintf(buf, sizeof(buf), "%s", line);
	for (char *w = strtok(buf, " "); w && argc < 8; w = strtok(NULL, " ")) {
		argv[argc++] = w;
	}
	printf("GFX %s\n", line);
	const char *e = g_gfx(argc, argv, reply);
	printf("%s\n", e ? e : "OK");
}

static void table(const char *nv)
{
	char in[64];
	g_nv = nv;
	ansiPrintg("7-8-9 4-5-6 1-2-3 | # <>^v", in, sizeof(in), true);
	char *o = glyphApply(in, 4);
	printf("%-16s ", nv);
	show(o ? o : "(null)");
	printf("\n");
	free(o);
}

int main(void)
{
	char o[256];
	glyphInit();

	printf("[tables from card/sys/graphics.cfg]\n");
	gfx("LOAD");
	const char *names[] = { "ascii", "dec", "utf8", "utf8:sgl.thk.50", "utf8:sgl.thn.25", "utf8:dbl.tri.75",
	                        "utf8:nope", "bogus", NULL };
	for (int i = 0; names[i]; i++) {
		table(names[i]);
	}
	gfx("LOAD nofile");
	gfx("LOAD bad1f");				/* 0x1F (mirror frame start) refused */
	gfx("LOAD");
	gfx("MODE utf8:nope.name.longer.than.26chx");
	gfx("MODE utf8:dbl.thk.25");
	gfx("MODE utf8:nope");
	gfx("UART utf8:nope");
	gfx("MODE UTF8");
	rename("card/sys/graphics.cfg", "card/sys/gone.cfg");
	gfx("MODE utf8:dbl.thk.25");
	gfx("BLE dec");
	rename("card/sys/gone.cfg", "card/sys/graphics.cfg");
	g_nv = "ascii";

	printf("[ansi text functions]\n");
	printf("%s ", ansiPrintg("7\\i9rx\\ilr-\\ip\\\\i \\n", o, sizeof(o), true) ? "ERR" : "ok");
	show(o);
	printf("|\n");
	printf("%s ", ansiPrintg("7-9 \\x \\iq", o, sizeof(o), false) ? "ERR" : "ok");
	show(o);
	printf("|\n");
	printf("%s\n", ansiPrintg("\\iq", o, sizeof(o), true));
	printf("%s\n", ansiPrintg("7-9-7-9", o, 4, true));
	printf("%s ", ansiUnescape("\\g7\\g-\\n\\\\\\#\\$\\3\\pb.\\ip\\x", o, sizeof(o)) ? "ERR" : "ok");
	show(o);
	printf("|\n");
	printf("%s\n", ansiUnescape("\\gq", o, sizeof(o)));

	printf("[GFX SHOW]\n");
	gfx("SHOW test");
	gfx("SHOW test.gfx map");
	gfx("SHOW test OBELISK");
	gfx("SHOW test map2");
	gfx("SHOW test EMPTY");
	gfx("SHOW test lines");
	gfx("SHOW test x");
	gfx("SHOW test nosuch");
	gfx("SHOW nofile");
	gfx("SHOW ../sys/graphics.cfg");
	for (int i = 1; i <= 5; i++) {
		char l[32];
		snprintf(l, sizeof(l), "SHOW bad%d a", i);
		gfx(l);
	}
	printf("[shipped demo.gfx]\n");
	gfx("SHOW demo");
	return 0;
}
