#pragma once

/*
 * The game engine's three queues (game.h section 3): the portable core, also
 * built for the PC test (tests/gametest). No locking here: game.c holds its
 * lock around every call.
 *   - GAME_Q_RT kept in time order (t.ms), earliest first; INPUT and STDIO
 *     first in, first out.
 *   - A queue that is off gets nothing, except STOP / OVERFLOW (always RT).
 *   - A full queue: the message is lost and an OVERFLOW message (text = queue
 *     name, cnt = lost) goes to the front of RT with t.ms 0 - replacing RT's
 *     last entry if RT is full too; while it waits, more losses raise cnt.
 */

#include "game.h"

void gqInit(void);

/* Queues in mask on / off. */
void gqEnable(gameQueue_t mask, bool on);
bool gqEnabled(gameQueue_t q);

/* Queue a message (text copied; NULL = ""). The time t is the caller's. */
void gqPut(gameQueue_t q, gameMsgType_t type, const char *text, int n, int cnt, gameStop_t reason,
           void (*reply)(const char *), const gameTime_t *t);

/* Take the message with the earliest t.ms from the queues in mask (equal:
 * the one queued first). Its text is handed over: *owned = the buffer the
 * caller frees later (m->text points into it). GAME_Q_NONE = none. */
gameQueue_t gqTake(gameQueue_t mask, gameMsg_t *m, char **owned);

/* Drop what is queued in mask, except STOP and OVERFLOW. */
void gqFlush(gameQueue_t mask);

/* Empty all queues (end of engine mode); enables back to the default. */
void gqClear(void);

int gqCount(gameQueue_t q);
