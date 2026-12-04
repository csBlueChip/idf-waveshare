/*
 * demotest.c - PC test of the demo engine (src/engine/demo.c) on a stub of
 * the game API: the real queues (src/gameq.c), a list of player lines and
 * system messages, gameCmd / gprint* printed. Run by ../scrtest/run.sh.
 */

#include "game.h"
#include "gameq.h"
#include "gameout.h"
#include "ansi.h"
#include "sd.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static uint64_t s_ms = 1000;
static char    *s_owned;

typedef struct {
	gameMsgType_t type;
	const char   *text;
	int           n;
} feed_t;

static void out(const char *kind, const char *shown, const char *sent);

static void reply(const char *text)
{
	printf("  [reply] \"%s\"\n", text);
}

static const feed_t s_feed[] = {
	{ GAME_M_INPUT, "help", 0 },
	{ GAME_M_INPUT, "take candle", 0 },
	{ GAME_M_INPUT, "inv", 0 },
	{ GAME_M_TIMER, "", 1 },
	{ GAME_M_INPUT, "n", 0 },
	{ GAME_M_INPUT, "drop candle", 0 },	/* lit picture + candle sprite */
	{ GAME_M_INPUT, "take candle", 0 },
	{ GAME_M_INPUT, "talk", 0 },
	{ GAME_M_COMMAND, "GET solved", 0 },
	{ GAME_M_COMMAND, "ADD gold 10", 0 },
	{ GAME_M_EVENT, "SCRIPT riddle.ask END|1", 0 },	/* its result: solved */
	{ GAME_M_COMMAND, "GET solved", 0 },
	{ GAME_M_COMMAND, "FOO bar", 0 },
	{ GAME_M_INPUT, "hello", 0 },		/* RAM script, chained on END */
	{ GAME_M_EVENT, "SCRIPT hello.greet END", 0 },
	{ GAME_M_EVENT, "SCRIPT hello.greet END", 0 },
	{ GAME_M_EVENT, "SCRIPT hello.greet END", 0 },	/* the third: no more CALLs */
	{ GAME_M_INPUT, "w", 0 },
	{ GAME_M_INPUT, "s", 0 },
	{ GAME_M_INPUT, "e", 0 },
	{ GAME_M_INPUT, "take coin", 0 },
	{ GAME_M_INPUT, "drop candle", 0 },
	{ GAME_M_EVENT, "BTN 1 SHORT", 0 },
	{ GAME_M_INPUT, "flood", 0 },
	{ GAME_M_EVENT, "UI DISCONNECT", 0 },
	{ GAME_M_EVENT, "UI CONNECT fw:0.8.0", 0 },
	{ GAME_M_INPUT, "log on", 0 },
	{ GAME_M_INPUT, "inv", 0 },
	{ GAME_M_OUT, "prompt (no new line): ", 0 },	/* as from PRINT "..."_ */
	{ GAME_M_INPUT, "look", 0 },
	{ GAME_M_INPUT, "log colour ipl", 0 },
	{ GAME_M_INPUT, "log gfx gc", 0 },
	{ GAME_M_INPUT, "look", 0 },
	{ GAME_M_OUT, "raw DEC: \x1b(0lqk\x1b(B\n", 0 },	/* as from gprintRaw */
	{ GAME_M_INPUT, "log esc double", 0 },
	{ GAME_M_INPUT, "log colour ipn", 0 },
	{ GAME_M_INPUT, "look", 0 },
	{ GAME_M_INPUT, "log colour ansi", 0 },
	{ GAME_M_INPUT, "log gfx ascii", 0 },
	{ GAME_M_INPUT, "log esc single", 0 },
	{ GAME_M_INPUT, "look", 0 },
	{ GAME_M_INPUT, "log colour red", 0 },
	{ GAME_M_INPUT, "log off", 0 },
	{ GAME_M_INPUT, "time", 0 },
	{ GAME_M_INPUT, "save", 0 },
	{ GAME_M_INPUT, "load", 0 },
	{ GAME_M_INPUT, "xyzzy", 0 },
	{ GAME_M_INPUT, "", 0 },
	{ GAME_M_INPUT, "quit", 0 },
	{ GAME_M_INPUT, "look", 0 },		/* after quit: ignored */
};
static size_t s_next;

void gameNow(gameTime_t *t)
{
	t->ms   = s_ms;
	t->real = false;
	snprintf(t->ts, sizeof(t->ts), "b0001_%06u.%03u", (unsigned)(s_ms / 1000 % 1000000), (unsigned)(s_ms % 1000));
}

static void put(gameQueue_t q, gameMsgType_t type, const char *text, int n, void (*r)(const char *),
                gameStop_t reason)
{
	gameTime_t t;
	s_ms += 10;
	gameNow(&t);
	gqPut(q, type, text, n, 1, reason, r, &t);
}

gameQueue_t gameGet(gameQueue_t mask, gameMsg_t *m, int timeoutMs)
{
	free(s_owned);
	s_owned = NULL;
	for (;;) {
		gameQueue_t q = gqTake(mask, m, &s_owned);
		if (q != GAME_Q_NONE) {
			return q;
		}
		if (s_next >= sizeof(s_feed) / sizeof(s_feed[0])) {
			printf("** feed empty: the engine did not return\n");
			exit(1);
		}
		const feed_t *f = &s_feed[s_next++];
		switch (f->type) {
		case GAME_M_INPUT:
			printf("> %s\n", f->text);
			put(GAME_Q_STDIO, GAME_M_IN, f->text, 0, NULL, 0);
			put(GAME_Q_INPUT, GAME_M_INPUT, f->text, 0, NULL, 0);
			break;
		case GAME_M_OUT:
			out("[script] ", f->text, f->text);
			break;
		case GAME_M_COMMAND:
			printf("[GAME %s]\n", f->text);
			put(GAME_Q_RT, f->type, f->text, f->n, reply, 0);
			break;
		default:
			if (f->type == GAME_M_EVENT) {
				printf("[event %s]\n", f->text);
			} else {
				printf("[timer %d]\n", f->n);
			}
			put(GAME_Q_RT, f->type, f->text, f->n, NULL, 0);
			break;
		}
	}
}

void gameQEnable(gameQueue_t mask, bool on)
{
	gqEnable(mask, on);
}

void gameQueueInput(const gameMsg_t *m)
{
	put(GAME_Q_INPUT, GAME_M_INPUT, m->text, 0, NULL, 0);
}

void gameStop(gameStop_t reason)
{
	printf("[gameStop %d]\n", reason);
	gameTime_t t = { .ms = 0 };
	gqPut(GAME_Q_RT, GAME_M_STOP, "", 0, 0, reason, NULL, &t);
}

/* RAM scripts: the parse itself is tested by tests/scrtest (-ram); here
 * only what the demo asks for */
const char *gameScript(const char *name, const char *p, size_t len)
{
	printf("[gameScript %s, %u bytes]\n", name, (unsigned)(len ? len : (p ? strlen(p) : 0)));
	return NULL;
}

const char *gameScriptFile(const char *name, const char *file)
{
	char  path[96];
	snprintf(path, sizeof(path), SD_MOUNT_POINT "/games/demo/scripts/%s.s", file);
	FILE *f = fopen(path, "rb");
	printf("[gameScriptFile %s <- %s.s%s]\n", name, file, f ? "" : ": not found");
	if (!f) {
		return "not found";
	}
	fclose(f);
	return NULL;
}

const char *gameCmd(const char *line, void (*r)(const char *text))
{
	printf("[cmd %s%s]\n", line, r ? "" : " (replies to the client)");
	if (!strcmp(line, "ROT") && r) {			/* portrait: the demo switches */
		r("rot:0 W:172 H:320\n");
		r("OK\n");
	}
	if (strncmp(line, "IMG ", 4) == 0) {		/* a card copy of sd/images */
		static char err[80];
		char        name[32] = "", path[96];
		sscanf(line + 4, "%31s", name);
		snprintf(path, sizeof(path), SD_MOUNT_POINT "/images/%s.png", name);
		FILE *f = fopen(path, "rb");
		if (!f) {
			snprintf(err, sizeof(err), "file not found: /images/%s.png", name);
			return err;
		}
		fclose(f);
	}
	return NULL;
}

/* gameStdout() as the system does it; UTF8 / ASCII: no glyph tables here, so
 * the ASCII fallback (glyph.c's tables are tested by glyphtest). */
static gameColour_t s_col;
static gameGfx_t    s_gfx;
static gameEsc_t    s_esc;

void gameStdout(gameColour_t colour, gameGfx_t gfx, gameEsc_t esc)
{
	printf("[gameStdout %d %d %d]\n", colour, gfx, esc);
	s_col = colour;
	s_gfx = gfx;
	s_esc = esc;
}

/* shown: the engine's text; sent: what the client gets (its copy queued) */
static void out(const char *kind, const char *shown, const char *sent)
{
	printf("%s", kind);
	for (const char *p = shown; *p; p++) {
		if (*p == 0x1b) {
			fputs("^[", stdout);		/* ESC visible */
		} else {
			putchar(*p);
		}
	}
	char *d = s_col == GAME_COL_ANSI ? NULL : gameOutDec(sent);	/* as game.c */
	char *o = gameOutConv(d ? d : sent, s_col, s_gfx, s_esc);
	free(d);
	put(GAME_Q_STDIO, GAME_M_OUT, o, 0, NULL, 0);
	free(o);
}

void gprintRaw(const char *text)
{
	out("", text, text);
}

void gprint(const char *text)
{
	char u[2048], f[4096];
	if (ansiUnescape(text, u, sizeof(u))) {
		snprintf(u, sizeof(u), "%s", text);
	}
	ansiFrame(u, ANSI_NONE, ANSI_NONE, f, sizeof(f));
	out("(p) ", text, f);
}

void gprintg(const char *text)
{
	char u[2048], f[4096];
	if (ansiPrintg(text, u, sizeof(u), true)) {
		snprintf(u, sizeof(u), "%s", text);
	}
	ansiFrame(u, ANSI_NONE, ANSI_NONE, f, sizeof(f));
	out("(g) ", text, f);
}

static void cat(const char *path)
{
	FILE *f = fopen(path, "r");
	char  line[256];
	printf("---- %s\n", path);
	while (f && fgets(line, sizeof(line), f)) {
		for (char *p = line; *p; p++) {
			if (*p == 0x1b) {
				fputs("^[", stdout);	/* ESC visible */
			} else {
				putchar(*p);
			}
		}
	}
	if (f) {
		fclose(f);
	}
}

int main(void)
{
	const char *argv[] = { "demo", "reset", "tester" };
	mkdir(SD_MOUNT_POINT "/games/demo/tester", 0777);	/* an old game: reset deletes it */
	FILE *old = fopen(SD_MOUNT_POINT "/games/demo/tester/slot.sav", "w");
	if (old) {
		fputs("room garden\ngold 99\n", old);
		fclose(old);
	}
	gqInit();
	gameMain(3, argv);
	printf("gameMain returned\n");
	cat(SD_MOUNT_POINT "/games/demo/tester/slot.sav");
	cat(SD_MOUNT_POINT "/games/demo/tester/log.txt");
	return 0;
}
