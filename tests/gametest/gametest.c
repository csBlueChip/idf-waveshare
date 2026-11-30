/* PC test of the game engine queues (src/gameq.c) and gameStdout() (src/gameout.c). Run by tests/scrtest/run.sh. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gameq.h"
#include "gameout.h"
#include "ansi.h"

static const char *TY[] = { "INPUT", "EVENT", "TIMER", "COMMAND", "STOP", "OVERFLOW", "OUT", "IN" };

static gameTime_t at(uint64_t ms)
{
	gameTime_t t = { .ms = ms };
	snprintf(t.ts, sizeof(t.ts), "%llu", (unsigned long long)ms);
	return t;
}

static void put(gameQueue_t q, gameMsgType_t ty, const char *text, uint64_t ms)
{
	gameTime_t t = at(ms);
	gqPut(q, ty, text, 0, 0, GAME_STOP_QUIT, NULL, &t);
}

static void drain(const char *label, gameQueue_t mask)
{
	gameMsg_t m;
	char     *own;
	printf("[%s]", label);
	while (gqTake(mask, &m, &own) != GAME_Q_NONE) {
		printf(" %s:%s(%s%s%d)", m.q == GAME_Q_RT ? "rt" : m.q == GAME_Q_INPUT ? "in" : "io", TY[m.type],
		       m.text, m.cnt ? " cnt " : " t ", m.cnt ? m.cnt : (int)m.t.ms);
		free(own);
	}
	printf("\n");
}

/* gameStdout() conversion: ESC shown as ^[, glyph markers as <code> */
static void show(const char *s)
{
	for (; *s; s++) {
		int g = ansiGlyphIndex((unsigned char)*s);
		if (g >= 0) {
			printf("<%c>", ANSI_GLYPH_CODES[g]);
		} else if (*s == 0x1b) {
			printf("^[");
		} else if (*s == '\n') {
			printf("\\n");
		} else {
			putchar(*s);
		}
	}
}

static void conv(const char *in, gameColour_t c, gameGfx_t g, gameEsc_t e)
{
	static const char *const C[] = { "NONE", "ANSI", "IPN", "IPL" }, *const G[] = { "UTF8", "ASCII", "GC" },
	                         *const E[] = { "SINGLE", "DOUBLE" };
	char *d = c == GAME_COL_ANSI ? NULL : gameOutDec(in);	/* as game.c */
	char *o = gameOutConv(d ? d : in, c, g, e);
	free(d);
	printf("[%s %s %s] ", C[c], G[g], E[e]);
	show(in);
	printf(" -> ");
	show(o ? o : "(null)");
	printf("\n");
	free(o);
}

static void convAll(void)
{
	char in[200], box[64];
	ansiUnescape("\\i1red\\ilg green\\p4 blue\\plc cyan\\ip C:\\\\games\\n", in, sizeof(in));
	ansiPrintg("7-9 |x|", box, sizeof(box), true);
	strcat(box, "\x1b[K\x1b(0q\x1b(B\x1b[1;33m!\x1b[0m\x1b[m_");
	for (int c = 0; c < 4; c++) {
		conv(in, (gameColour_t)c, GAME_GFX_UTF8, GAME_ESC_SINGLE);
	}
	conv(in, GAME_COL_IPN, GAME_GFX_UTF8, GAME_ESC_DOUBLE);
	conv(in, GAME_COL_NONE, GAME_GFX_UTF8, GAME_ESC_DOUBLE);
	for (int g = 0; g < 3; g++) {
		conv(box, GAME_COL_NONE, (gameGfx_t)g, GAME_ESC_SINGLE);
	}
	conv(box, GAME_COL_ANSI, GAME_GFX_GC, GAME_ESC_SINGLE);
	conv(box, GAME_COL_IPL, GAME_GFX_GC, GAME_ESC_DOUBLE);
	conv("no codes, no new line", GAME_COL_IPN, GAME_GFX_GC, GAME_ESC_SINGLE);
	conv("\x1b[?25l\x1b[38;5;200mx", GAME_COL_IPN, GAME_GFX_UTF8, GAME_ESC_SINGLE);
	/* DEC line drawing sent raw: l q k / x a x / m q j, ` kept, outside: letters */
	const char *dec = "lqk\x1b(0lqk\n\x1b(0xax`\x1b(B xax\n\x1b(0mqj\x1b(Bmqj";
	conv(dec, GAME_COL_NONE, GAME_GFX_GC, GAME_ESC_SINGLE);
	conv(dec, GAME_COL_NONE, GAME_GFX_ASCII, GAME_ESC_SINGLE);
	conv(dec, GAME_COL_ANSI, GAME_GFX_GC, GAME_ESC_SINGLE);
}

int main(void)
{
	gqInit();
	/* realtime by time, input / stdio FIFO, mixed mask by time */
	put(GAME_Q_RT, GAME_M_EVENT, "BTN 1 SHORT", 300);
	put(GAME_Q_RT, GAME_M_EVENT, "IMU TAP", 100);
	put(GAME_Q_RT, GAME_M_TIMER, "", 200);
	put(GAME_Q_INPUT, GAME_M_INPUT, "look", 150);
	put(GAME_Q_INPUT, GAME_M_INPUT, "north", 120);
	drain("rt only", GAME_Q_RT);
	drain("input only", GAME_Q_INPUT);
	put(GAME_Q_RT, GAME_M_EVENT, "late", 500);
	put(GAME_Q_INPUT, GAME_M_INPUT, "first", 400);
	put(GAME_Q_RT, GAME_M_EVENT, "same time", 400);
	drain("rt+input by time", GAME_Q_RT | GAME_Q_INPUT);

	/* stdio is off by default; on: queued */
	put(GAME_Q_STDIO, GAME_M_OUT, "not kept", 10);
	gqEnable(GAME_Q_STDIO, true);
	put(GAME_Q_STDIO, GAME_M_OUT, "kept", 11);
	drain("stdio", GAME_Q_STDIO);

	/* overflow: input holds 4; 3 more lost -> one OVERFLOW cnt 3 first */
	for (int i = 0; i < 7; i++) {
		char t[8];
		snprintf(t, sizeof(t), "in%d", i);
		put(GAME_Q_INPUT, GAME_M_INPUT, t, 1000 + i);
	}
	put(GAME_Q_RT, GAME_M_EVENT, "ev", 900);
	drain("overflow", GAME_Q_ALL);

	/* realtime full + overflow of realtime itself: last entry replaced */
	for (int i = 0; i < GAME_Q_RT_MAX + 2; i++) {
		put(GAME_Q_RT, GAME_M_EVENT, "e", 2000 + i);
	}
	printf("rt count %d\n", gqCount(GAME_Q_RT));
	gameMsg_t m;
	char     *own;
	gqTake(GAME_Q_RT, &m, &own);
	printf("first: %s %s cnt %d\n", TY[m.type], m.text, m.cnt);
	free(own);
	gqClear();

	/* RT off: events lost, STOP still arrives; flush keeps STOP */
	gqEnable(GAME_Q_RT, false);
	put(GAME_Q_RT, GAME_M_EVENT, "dropped", 1);
	put(GAME_Q_RT, GAME_M_STOP, "", 2);
	gqEnable(GAME_Q_RT, true);
	put(GAME_Q_RT, GAME_M_EVENT, "flushed", 3);
	put(GAME_Q_INPUT, GAME_M_INPUT, "flushed too", 4);
	gqFlush(GAME_Q_RT | GAME_Q_INPUT);
	drain("after flush", GAME_Q_ALL);
	gqClear();
	convAll();
	return 0;
}
