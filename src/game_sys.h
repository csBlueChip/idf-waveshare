#pragma once

/* The system's side of the game engine API (game.c): hooks the rest of the
 * firmware calls. The engine's side is game.h. */

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"
#include "game.h"

/* Register GAME. */
esp_err_t gameInit(void);

/* Engine mode is on (also while it is ending). */
bool gameActive(void);

/* The caller is the engine task (gameCmd: TIMER = the engine's timers). */
bool gameIsCaller(void);

/* "/games/<game>" while engine mode is on, else NULL (script search path). */
const char *gameHome(void);

/* Main task: a typed line. true = engine mode took it (to the engine, the
 * running script, dev mode); false = the UI handles it as usual. */
bool gameLine(const char *line);

/* Script INPUT starts waiting: a line typed earlier for it (true). */
bool gameHeldTake(char *out, size_t n);

/* An engine-started script ended (its slot is free): endText (its final
 * <<SCRIPT ... END|STOPPED|ERR ...>>, or NULL) goes to the engine as an
 * EVENT, then the lines still held to its input queue - in one step, so the
 * engine sees END first and a script it starts next cannot take those lines.
 * true = endText was queued for the engine (the caller sends nothing). */
bool gameScriptEnded(const char *endText);

/* An event line "<<...>>\n": true = it went to the engine (the client does
 * not get it, except in dev mode, where it is sent to the client too). */
bool gameEvent(const char *text);

/* Text sent to the client: a copy for GAME_Q_STDIO (if it is on). */
void gameStdioOut(const char *text);

/* The client went / came back. true = engine mode handles it (no Wait
 * screen, no onConnect): the engine gets UI DISCONNECT / UI CONNECT. */
bool gameDisconnected(void);
bool gameReconnected(void);

/* End engine mode from another task: STOP, then up to GAME_STOP_GRACE_MS for
 * the engine to return, else its task is deleted. (UI switch, FILES, REBOOT,
 * GAME STOP.) Nothing if engine mode is off or the caller is the engine. */
void gameEnd(gameStop_t reason);

/* gameCmd: UI / FILES / REBOOT from the engine - queue a STOP, run the line
 * once engine mode has ended. true = handled. */
bool gameIntercept(const char *line);
