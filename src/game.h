#pragma once

/*
 * Game engine API (GAME_API.txt): the boundary between the firmware (the
 * system) and a game engine. The engine includes this file and provides
 * gameMain(); everything else here is the system's.
 *
 * Before including it the engine states the lowest API version it works with:
 *     #define GAME_API_VERSION_MIN 1
 *     #include "game.h"
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GAME_API_VERSION	1

#if defined(GAME_API_VERSION_MIN) && GAME_API_VERSION < GAME_API_VERSION_MIN
#error "game.h: this firmware's GAME_API_VERSION is older than the engine needs"
#endif

#define GAME_TASK_STACK		16384	/* the engine task's stack (bytes) */
#define GAME_TASK_PRIO		3	/* below the UI tasks */
#define GAME_STOP_GRACE_MS	5000	/* after a STOP: time to return from gameMain */
#define GAME_DISCONNECT_MS	60000	/* client gone: time to come back */
#define GAME_CMD_WAIT_MS	10000	/* GAME <words> from a script: longest wait for the reply */
#define GAME_ARGS_MAX		16
#define GAME_HELD_MAX		8	/* lines typed for a script that is not at INPUT */

/* ---- 1. life cycle ---- */

typedef enum {
	GAME_STOP_QUIT,		/* the engine: the player quit */
	GAME_STOP_ERROR,	/* the engine: it cannot go on */
	GAME_STOP_CMD,		/* GAME STOP */
	GAME_STOP_SESSION,	/* the client did not come back */
	GAME_STOP_UI_SWITCH,	/* the UI changed to another interface */
	GAME_STOP_DISK,		/* FILES: USB disk / SD manager */
	GAME_STOP_REBOOT,	/* REBOOT */
} gameStop_t;

/* The engine (provided by it, run in its own task). argv[0] = the game,
 * argv[1..] its arguments; argv is valid until gameMain returns. Returning
 * ends engine mode. */
void gameMain(int argc, const char *argv[]);

/* The engine ends engine mode: a STOP message with this reason is queued;
 * the engine then returns from gameMain(). Engine task. */
void gameStop(gameStop_t reason);

/* ---- 2. time ---- */

typedef struct {
	uint64_t ms;		/* uptime in ms: never jumps - use it for durations */
	bool     real;		/* the clock is set: ts is real time */
	char     ts[24];	/* "20261129_143005.250" or "b002A_001523.250" */
} gameTime_t;

/* Now. Any task. */
void gameNow(gameTime_t *t);

/* ---- 3. queues ---- */

typedef enum {
	GAME_Q_NONE  = 0,
	GAME_Q_RT    = 1 << 0,	/* realtime: events, timers, commands, stop */
	GAME_Q_INPUT = 1 << 1,	/* turn-based: typed lines */
	GAME_Q_STDIO = 1 << 2,	/* copies of the client's I/O */
	GAME_Q_ALL   = GAME_Q_RT | GAME_Q_INPUT | GAME_Q_STDIO,
} gameQueue_t;

#define GAME_QUEUES		3
#define GAME_Q_RT_MAX		16
#define GAME_Q_INPUT_MAX	4
#define GAME_Q_STDIO_MAX	16

/* ---- 4. messages ---- */

typedef enum {
	GAME_M_INPUT,		/* Q_INPUT: a line the player typed */
	GAME_M_EVENT,		/* Q_RT: an event, text without << >> ("BTN 1 SHORT") */
	GAME_M_TIMER,		/* Q_RT: engine timer n fired cnt times */
	GAME_M_COMMAND,		/* Q_RT: GAME <words> from a script; answer with reply() */
	GAME_M_STOP,		/* Q_RT (critical): leave now - reason */
	GAME_M_OVERFLOW,	/* Q_RT (critical): text = queue name, cnt = lost */
	GAME_M_OUT,		/* Q_STDIO: text sent to the client */
	GAME_M_IN,		/* Q_STDIO: a line received from the client */
} gameMsgType_t;

typedef struct {
	gameQueue_t   q;	/* the queue it came from */
	gameMsgType_t type;
	uint32_t      seq;	/* arrival order, over all queues */
	gameTime_t    t;	/* when it was queued */
	int           n, cnt;	/* TIMER: timer n, ticks; OVERFLOW: cnt lost */
	gameStop_t    reason;	/* STOP */
	void        (*reply)(const char *text);	/* COMMAND: the script's answer */
	size_t        len;	/* bytes in text */
	const char   *text;	/* NUL-terminated, any length ("" if none) */
} gameMsg_t;

/* m->text belongs to the system and is valid only until the next gameGet().
 *
 *   gameGet(...); char *keep = m->text;         gameGet(...); print(keep);              -> undefined behaviour
 *   gameGet(...); char *keep = strdup(m->text); gameGet(...); print(keep); free(keep);  -> correct
 */

/* The next message from the queues in mask. timeoutMs: 0 = poll, < 0 =
 * block until one arrives, > 0 = at most that long. Returns its queue (m->q
 * too); GAME_Q_NONE = nothing. Engine task. */
gameQueue_t gameGet(gameQueue_t mask, gameMsg_t *m, int timeoutMs);

/* Queues in mask on / off (off: nothing is queued). Default RT and INPUT on,
 * STDIO off. STOP and OVERFLOW always reach GAME_Q_RT. Engine task. */
void gameQEnable(gameQueue_t mask, bool on);

/* A copy of m (text too) at the end of GAME_Q_INPUT. Engine task. */
void gameQueueInput(const gameMsg_t *m);

/* How copies of the client's output (GAME_M_OUT) are written; the client
 * sees no change. Default NONE, UTF8, SINGLE; reset when engine mode ends.
 *   colour  NONE  colour codes removed      ANSI  escape codes as sent
 *           IPN   \i1 \i91 \p4 \p94 (\ip \id \pd)
 *           IPL   \ir \ilr \pb \plb (\ip \id \pd)
 *   gfx     UTF8 / ASCII  box glyphs as PRINTG draws them with the utf8 /
 *                         ascii table;  GC  glyph codes \g7 ...
 *           (raw DEC drawing, ESC(0 lqk ESC(B, too; ANSI: kept as sent)
 *   esc     SINGLE  a literal \ is written \\ when codes are written
 *                   (IPN / IPL / GC), else as it is
 *           DOUBLE  as SINGLE, then every \ doubled (\\i1, \\\\)
 * The text keeps its own new lines (PRINT "..."_ has none). Engine task. */
typedef enum { GAME_COL_NONE, GAME_COL_ANSI, GAME_COL_IPN, GAME_COL_IPL } gameColour_t;
typedef enum { GAME_GFX_UTF8, GAME_GFX_ASCII, GAME_GFX_GC } gameGfx_t;
typedef enum { GAME_ESC_SINGLE, GAME_ESC_DOUBLE } gameEsc_t;

void gameStdout(gameColour_t colour, gameGfx_t gfx, gameEsc_t esc);

/* ---- 6. RAM scripts ---- */

/* A script kept in RAM, parsed once: every CALL / RUN of name (by the engine,
 * its scripts, or !! lines in dev mode) uses it without reading or parsing.
 * It overrides a card script of that name. name: letters, digits, '_' (max
 * 31). INSERTs are expanded from the game's search path and parsed with it;
 * literal CALL targets are found at each run (RAM script, else from the card
 * as usual). Max GAME_SCRIPTS_MAX entries, each at most 32 KB with INSERTs;
 * all forgotten when engine mode ends. Also while a script runs: it is
 * parsed in the engine task; a run using one that is replaced or forgotten
 * keeps the old one until it ends. Returns NULL, or: "bad name",
 * "not found", "too big", "too many", "no memory", "no engine", or the load
 * error ("name:line: reason"). Engine task. */
#define GAME_SCRIPTS_MAX	32

/* a] text in RAM: p, len bytes (len 0 = strlen(p)); copied, so the engine may
 *    free it. p NULL = forget name (either kind). Same name again = replace
 *    (a failed load keeps the old one). */
const char *gameScript(const char *name, const char *p, size_t len);

/* b] script file found as a game's CALL finds it (SD:/games/<game>/scripts/
 *    file.s, then SD:/scripts/file.s), read now and kept as name. */
const char *gameScriptFile(const char *name, const char *file);

/* ---- 5. engine -> system ---- */

/* Run one command line as if typed. reply: each reply line ("OK" / "ERR ..."
 * last), before gameCmd returns; NULL = the reply lines go to the client
 * (the final OK is not shown). Returns NULL = OK, else the error text,
 * valid until the next gameCmd. Engine task. */
const char *gameCmd(const char *line, void (*reply)(const char *text));

/* Text of any length to the client, as one message. Engine task. */
void gprintRaw(const char *text);	/* as it is */
void gprint(const char *text);		/* as PRINT: \n \\ \# \$ \gX \i.. \p.. */
void gprintg(const char *text);		/* as PRINTG: code characters are glyphs */
