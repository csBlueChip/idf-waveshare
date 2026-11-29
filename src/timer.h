#pragma once

/*
 * TIMER: timers for three owners - the UI (the client), the running script
 * and the game engine - each with its own numbers 1..max, so they never
 * collide. Portable core (timer.c, also in the PC tests); the platform side
 * (timer_esp.c on the board, tests/scrtest/host.c on the PC) supplies the
 * timerPort*() functions below.
 *
 *   TIMER                       list the caller's set timers, one per line:
 *                               n:1 on:1 first:500 rpt:500 next:120
 *                               (UI: every owner, with owner:ui|script|engine)
 *   TIMER n                     that timer's line
 *   TIMER n STOP|0              stop it
 *   TIMER n ms [msRpt]          fire once after ms, then every msRpt (if > 0)
 *   TIMER MAX                   max:6 (UI: ui:3 script:6 engine:6)
 *   TIMER FREE [min]            n:x = the first timer from min (default 1)
 *                               not running, n:0 = none
 * On the UI only, an owner word first works on another owner's timers:
 *   TIMER SCRIPT|ENGINE ...     ERR no script / no engine if it is not there
 * A tick goes to its owner: the script (TIMER n [cnt] event: ON TIMER /
 * WAIT EVENT), the engine, or the client as <<TIMER n [cnt]>> (EVENTS TIMER
 * mutes it). cnt = ticks merged while the last one was not taken yet. All an
 * owner's timers are cleared when it ends (script end, engine stop, session).
 */

#include <stdbool.h>
#include <stdint.h>

#define TIMER_MAX_UI		3
#define TIMER_MAX_SCRIPT	6
#define TIMER_MAX_ENGINE	6
#define TIMER_MAX_MS		86400000	/* one day */

typedef enum { TIMER_UI, TIMER_SCRIPT, TIMER_ENGINE, TIMER_OWNERS } timerOwner_t;

typedef void (*timerReply_t)(const char *text);

/* The TIMER command for caller (argv = the words after TIMER). NULL or the
 * error text. */
const char *timerCmd(timerOwner_t caller, int argc, char *argv[], timerReply_t reply);

/* Timers of owner o: 1..timerMax(o). */
int timerMax(timerOwner_t o);

/* Stop and forget all of o's timers (o ended). */
void timerClear(timerOwner_t o);

/* Platform: timer o/n has fired (its one-shot ran out). Any task. */
void timerFired(timerOwner_t o, int n);

/* ---- supplied by the platform ---- */
int64_t timerPortNowMs(void);
void    timerPortLock(bool take);				/* the core's state */
void    timerPortStart(timerOwner_t o, int n, int ms);	/* one-shot after ms */
void    timerPortStop(timerOwner_t o, int n);		/* and drop its ticks not taken yet */
void    timerPortTick(timerOwner_t o, int n);		/* one tick to the owner (no lock held) */
bool    timerPortActive(timerOwner_t o);			/* script running / engine active (UI: true) */
