/* TIMER on the board: esp_timer one-shots for the core (timer.c), the TIMER
 * command, ticks to the script / the client / the engine. */
#include "timer.h"
#include "timer_esp.h"

#include <stdio.h>
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "cmd.h"
#include "script.h"
#include "ui.h"
#include "game_sys.h"

#define TIMER_SLOTS	(TIMER_MAX_UI + TIMER_MAX_SCRIPT + TIMER_MAX_ENGINE)

static SemaphoreHandle_t  s_lock;
static esp_timer_handle_t s_hw[TIMER_OWNERS][TIMER_MAX_SCRIPT > TIMER_MAX_UI ? TIMER_MAX_SCRIPT + 1 : TIMER_MAX_UI + 1];
static volatile int       s_uiCnt[TIMER_MAX_UI + 1];	/* UI ticks not sent yet */
static volatile int       s_enCnt[TIMER_MAX_ENGINE + 1];	/* engine ticks not given yet */
static timerEngineFn_t    s_engine;

static void        timerHwCb(void *arg);
static void        timerUiSend(int n);
static void        timerEngineGive(int n);
static const char *timerCmdEsp(int argc, char *argv[], cmdReply_t reply);

/* ================= Public API ================= */

esp_err_t timerInit(void)
{
	_Static_assert(TIMER_MAX_ENGINE <= TIMER_MAX_SCRIPT, "s_hw size");
	s_lock = xSemaphoreCreateMutex();
	if (!s_lock) {
		return ESP_ERR_NO_MEM;
	}
	for (int o = 0; o < TIMER_OWNERS; o++) {
		for (int n = 1; n <= timerMax(o); n++) {
			esp_timer_create_args_t a = { .callback = timerHwCb, .arg = (void *)(intptr_t)(o * 32 + n), .name = "timer" };
			if (esp_timer_create(&a, &s_hw[o][n]) != ESP_OK) {
				return ESP_ERR_NO_MEM;
			}
		}
	}
	return cmdRegister("TIMER", CMD_G_SYSTEM, 0, 4, timerCmdEsp,
	                   "TIMER - list the timers (UI: every owner)\n"
	                   "TIMER n - one timer\n"
	                   "TIMER n ms [msRpt] - fire after ms, then every msRpt\n"
	                   "TIMER n STOP|0 - stop it\n"
	                   "TIMER MAX - how many (UI: per owner)\n"
	                   "TIMER FREE [min] - the first timer from min not running (n:0 = none)\n"
	                   "TIMER SCRIPT|ENGINE ... - (UI) that owner's timers");
}

void timerEngine(timerEngineFn_t fn)
{
	if (!fn && s_engine) {
		timerClear(TIMER_ENGINE);
	}
	s_engine = fn;
}

void timerSessionEnd(void)
{
	if (s_lock) {
		timerClear(TIMER_UI);
	}
	for (int n = 0; n <= TIMER_MAX_ENGINE; n++) {
		s_enCnt[n] = 0;				/* a queued call of the old session is dropped */
	}
}

/* ================= Port (timer.h) ================= */

int64_t timerPortNowMs(void)
{
	return esp_timer_get_time() / 1000;
}

void timerPortLock(bool take)
{
	if (s_lock) {
		if (take) {
			xSemaphoreTake(s_lock, portMAX_DELAY);
		} else {
			xSemaphoreGive(s_lock);
		}
	}
}

void timerPortStart(timerOwner_t o, int n, int ms)
{
	if (s_hw[o][n]) {
		esp_timer_stop(s_hw[o][n]);
		esp_timer_start_once(s_hw[o][n], (uint64_t)ms * 1000);
	}
}

void timerPortStop(timerOwner_t o, int n)
{
	if (s_hw[o][n]) {
		esp_timer_stop(s_hw[o][n]);
	}
	if (o == TIMER_SCRIPT) {
		scriptTimerDrop(n);
	} else if (o == TIMER_UI) {
		s_uiCnt[n] = 0;
	} else {
		s_enCnt[n] = 0;
	}
}

void timerPortTick(timerOwner_t o, int n)
{
	if (o == TIMER_SCRIPT) {
		scriptTimerTick(n);
	} else if (o == TIMER_UI) {
		if (s_uiCnt[n]++ == 0 && !uiRunMain(timerUiSend, n)) {	/* merged until the main task sends it */
			s_uiCnt[n] = 0;
		}
	} else if (s_engine) {
		if (s_enCnt[n]++ == 0 && !uiRunMain(timerEngineGive, n)) {
			s_enCnt[n] = 0;
		}
	}
}

bool timerPortActive(timerOwner_t o)
{
	return o == TIMER_UI || (o == TIMER_SCRIPT ? scriptActive() : s_engine != NULL);
}

/* ================= Internals ================= */

static void timerHwCb(void *arg)
{
	int v = (int)(intptr_t)arg;
	timerFired((timerOwner_t)(v / 32), v % 32);
}

/* Main task: <<TIMER n [cnt]>> to the client (EVENTS TIMER 0 mutes it). */
static void timerUiSend(int n)
{
	int cnt = s_uiCnt[n];
	s_uiCnt[n] = 0;
	if (cnt <= 0) {
		return;					/* stopped meanwhile */
	}
	char text[32];
	if (cnt > 1) {
		snprintf(text, sizeof(text), "<<TIMER %d %d>>\n", n, cnt);
	} else {
		snprintf(text, sizeof(text), "<<TIMER %d>>\n", n);
	}
	uiSendText(text);
}

/* Main task: the engine's tick. */
static void timerEngineGive(int n)
{
	int cnt = s_enCnt[n];
	s_enCnt[n] = 0;
	timerEngineFn_t fn = s_engine;
	if (cnt > 0 && fn) {
		fn(n, cnt);
	}
}

static const char *timerCmdEsp(int argc, char *argv[], cmdReply_t reply)
{
	return timerCmd(scriptIsCaller() ? TIMER_SCRIPT : gameIsCaller() ? TIMER_ENGINE : TIMER_UI, argc, argv, reply);
}
