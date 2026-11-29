#pragma once

/* TIMER on the board (timer_esp.c); the command and its rules: timer.h. */

#include "esp_err.h"

/* Create the esp_timers, register TIMER. */
esp_err_t timerInit(void);

/* The engine's tick (main task): timer n fired cnt times since the last call. */
typedef void (*timerEngineFn_t)(int n, int cnt);

/* Engine mode on (fn) / off (NULL: the engine's timers are cleared). The
 * engine sets its own timers with timerCmd(TIMER_ENGINE, ...). */
void timerEngine(timerEngineFn_t fn);

/* The UI session ended: the UI's timers are cleared (ui.c). */
void timerSessionEnd(void);
