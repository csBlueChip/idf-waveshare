/* Game engine API, the system side (GAME_API.txt): engine mode, the GAME
 * command, the engine task, input / event / stdio routing, dev mode, the
 * end of engine mode. The queues themselves: gameq.c. */
#include "game.h"
#include "game_sys.h"
#include "gameq.h"
#include "gameout.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <sys/time.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "ansi.h"
#include "cmd.h"
#include "devpwd.h"
#include "glyph.h"
#include "lcd.h"
#include "led.h"
#include "nv.h"
#include "script.h"
#include "sys.h"
#include "timer.h"
#include "timer_esp.h"
#include "ui.h"

#define TAG		"game"
#define GAME_NAME_MAX	31
#define GAME_ARGBUF	(CMD_LINE_MAX + 1)

typedef enum { GS_IDLE, GS_RUNNING, GS_STOPPING } gameState_t;

static SemaphoreHandle_t   s_lock;		/* the queues, state */
static SemaphoreHandle_t   s_sig;		/* something for the waiting engine */
static SemaphoreHandle_t   s_exit;		/* the engine task has finished */
static SemaphoreHandle_t   s_endLock;		/* the end of engine mode: once */
static SemaphoreHandle_t   s_cmdLock;		/* GAME <words>: one exchange at a time */
static SemaphoreHandle_t   s_cmdSem;		/* ... its reply has come */
static volatile gameState_t s_state;
static TaskHandle_t        s_task;
static uiIf_t              s_ui;		/* the interface the game runs on */
static volatile bool       s_dev;		/* dev mode (this session) */
static volatile bool       s_away;		/* client gone, waiting for it */
static gameQueue_t         s_waitMask;		/* what the engine is blocked on */
static char               *s_cur;		/* text of the last message taken */
static char                s_args[GAME_ARGBUF];
static const char         *s_argv[GAME_ARGS_MAX];
static int                 s_argc;
static char                s_home[48];		/* /games/<game> */
static char                s_hintSaved[CMD_LINE_MAX + 1];	/* UI HINT before GAME START */
static char                s_after[CMD_LINE_MAX + 1];	/* to run when engine mode has ended */
static esp_timer_handle_t  s_awayTimer;

/* GAME <words> exchange */
static volatile uint32_t   s_cmdId, s_cmdOpenId;
static volatile bool       s_cmdOpen;		/* delivered, not answered */
static char                s_cmdReply[CMD_LINE_MAX + 1];

/* lines for a script that is not at INPUT */
static char               *s_held[GAME_HELD_MAX];
static int                 s_nHeld;

/* gameCmd replies */
static void              (*s_cmdUser)(const char *text);
static char                s_cmdErr[CMD_LINE_MAX + 1];

static void        gameTask(void *arg);
static void        gameFinish(gameStop_t reason);
static void        gamePut(gameQueue_t q, gameMsgType_t type, const char *text, int n, int cnt, gameStop_t r,
                           void (*reply)(const char *));
static void        gameReply(const char *text);
static void        gameTimerTick(int n, int cnt);
static void        gameAwayCb(void *arg);
static void        gameEndMain(int reason);
static void        gameRunAfter(int unused);
static const char *gameCmdGame(const char *args, cmdReply_t reply);
static int         gameSplit(char *buf, const char *argv[], int max);
static void        gameNoReply(const char *text) { }

/* ================= System side (game_sys.h) ================= */

esp_err_t gameInit(void)
{
	s_lock    = xSemaphoreCreateMutex();
	s_sig     = xSemaphoreCreateBinary();
	s_exit    = xSemaphoreCreateBinary();
	s_endLock = xSemaphoreCreateMutex();
	s_cmdLock = xSemaphoreCreateMutex();
	s_cmdSem  = xSemaphoreCreateBinary();
	if (!s_lock || !s_sig || !s_exit || !s_endLock || !s_cmdLock || !s_cmdSem) {
		return ESP_ERR_NO_MEM;
	}
	esp_timer_create_args_t a = { .callback = gameAwayCb, .name = "gameaway" };
	if (esp_timer_create(&a, &s_awayTimer) != ESP_OK) {
		return ESP_ERR_NO_MEM;
	}
	gqInit();
	return cmdRegisterRaw("GAME", CMD_G_SCRIPTS, gameCmdGame,
	                      "GAME START game [args] - start the game engine (/games/game/)\n"
	                      "GAME STOP - end it\n"
	                      "GAME words - (script) to the engine; GET $v = GAME words: its answer");
}

bool gameActive(void)
{
	return s_state != GS_IDLE;
}

bool gameIsCaller(void)
{
	return s_task && xTaskGetCurrentTaskHandle() == s_task;
}

const char *gameHome(void)
{
	return gameActive() ? s_home : NULL;
}

bool gameLine(const char *line)
{
	if (!gameActive()) {
		return false;
	}
	const char *p = line;
	while (*p == ' ' || *p == '\t') {
		p++;
	}
	bool devLine = strncasecmp(p, "!!DEVMODE", 9) == 0 && (p[9] == ' ' || p[9] == '\0');
	gamePut(GAME_Q_STDIO, GAME_M_IN, devLine ? "!!DEVMODE [redacted]" : line, 0, 0, 0, NULL);

	if (devLine) {						/* the one line that always works */
		const char *pw = p + 9;
		while (*pw == ' ') {
			pw++;
		}
		if (strcasecmp(pw, "off") == 0) {
			s_dev = false;
			uiSend("OK\n");
		} else if (devPasswordOk(pw)) {
			s_dev = true;
			uiSend("OK\n");
		} else {
			uiSend("ERR DEVMODE: wrong password\n");
		}
		return true;
	}
	if (s_dev && p[0] == '!' && p[1] == '!') {		/* dev mode: a system command */
		const char *c = p + 2;
		if (strncasecmp(c, "STOP NOW", 8) == 0 && (c[8] == '\0' || c[8] == ' ')) {
			xSemaphoreTake(s_lock, portMAX_DELAY);
			gqFlush(GAME_Q_INPUT | GAME_Q_RT);	/* STOP / OVERFLOW kept */
			for (int i = 0; i < s_nHeld; i++) {
				free(s_held[i]);
			}
			s_nHeld = 0;
			xSemaphoreGive(s_lock);
		}
		cmdExecute(c, uiSend);
		return true;
	}
	if (scriptActive()) {					/* a script owns the input */
		xSemaphoreTake(s_lock, portMAX_DELAY);
		bool given = scriptInputGive(line);
		if (!given) {
			if (s_nHeld < GAME_HELD_MAX && (s_held[s_nHeld] = strdup(line)) != NULL) {
				s_nHeld++;
			} else {
				gameTime_t t = { .ms = 0 };		/* lost: a critical OVERFLOW */
				gqPut(GAME_Q_RT, GAME_M_OVERFLOW, "held", 0, 1, 0, NULL, &t);
			}
		}
		xSemaphoreGive(s_lock);
		return true;
	}
	gamePut(GAME_Q_INPUT, GAME_M_INPUT, line, 0, 0, 0, NULL);
	return true;
}

bool gameHeldTake(char *out, size_t n)
{
	if (!gameActive()) {
		return false;
	}
	bool got = false;
	xSemaphoreTake(s_lock, portMAX_DELAY);
	if (s_nHeld > 0) {
		snprintf(out, n, "%s", s_held[0]);
		free(s_held[0]);
		memmove(&s_held[0], &s_held[1], sizeof(s_held[0]) * (s_nHeld - 1));
		s_nHeld--;
		got = true;
	}
	xSemaphoreGive(s_lock);
	return got;
}

/* "<<X ...>>\n" -> "X ..." in ev. false = not an event line. */
static bool gameEvText(const char *text, char *ev, size_t n)
{
	if (text[0] != '<' || text[1] != '<') {
		return false;
	}
	size_t l = strlen(text);
	while (l > 0 && (text[l - 1] == '\n' || text[l - 1] == '\r')) {
		l--;
	}
	if (l < 4 || text[l - 1] != '>' || text[l - 2] != '>') {
		return false;
	}
	snprintf(ev, n, "%.*s", (int)(l - 4 < n - 1 ? l - 4 : n - 1), text + 2);
	return true;
}

bool gameScriptEnded(const char *endText)
{
	if (!gameActive()) {
		return false;
	}
	char ev[160];
	bool sent = endText && gameEvText(endText, ev, sizeof(ev));
	gameTime_t t;
	gameNow(&t);
	xSemaphoreTake(s_lock, portMAX_DELAY);
	if (sent) {						/* END first, then the lines typed ahead */
		gqPut(GAME_Q_RT, GAME_M_EVENT, ev, 0, 0, 0, NULL, &t);
	}
	for (int i = 0; i < s_nHeld; i++) {			/* left over: the engine's turns */
		gqPut(GAME_Q_INPUT, GAME_M_INPUT, s_held[i], 0, 0, 0, NULL, &t);
		free(s_held[i]);
	}
	s_nHeld = 0;
	xSemaphoreGive(s_lock);
	xSemaphoreGive(s_sig);
	if (sent && s_dev) {
		uiSendText(endText);				/* the developer sees it too */
	}
	return sent;
}

bool gameEvent(const char *text)
{
	if (!gameActive() || text[0] != '<' || text[1] != '<') {
		return false;
	}
	size_t l = strlen(text);
	while (l > 0 && (text[l - 1] == '\n' || text[l - 1] == '\r')) {
		l--;
	}
	if (l < 4 || text[l - 1] != '>' || text[l - 2] != '>') {
		return false;
	}
	char ev[160];
	gameEvText(text, ev, sizeof(ev));
	gamePut(GAME_Q_RT, GAME_M_EVENT, ev, 0, 0, 0, NULL);
	if (s_dev) {
		uiSendText(text);				/* the developer sees it too */
	}
	return true;
}

/* gameStdout(): how GAME_M_OUT copies are written (default 0, 0, 0) */
static volatile gameColour_t s_outCol;
static volatile gameGfx_t    s_outGfx;
static volatile gameEsc_t    s_outEsc;

void gameStdout(gameColour_t colour, gameGfx_t gfx, gameEsc_t esc)
{
	s_outCol = colour;
	s_outGfx = gfx;
	s_outEsc = esc;
}

void gameStdioOut(const char *text)
{
	if (!gameActive() || !gqEnabled(GAME_Q_STDIO)) {
		return;
	}
	gameColour_t col = s_outCol;
	gameGfx_t    gfx = s_outGfx;
	gameEsc_t    esc = s_outEsc;
	char *dec = col == GAME_COL_ANSI ? NULL : gameOutDec(text);	/* raw DEC drawing -> markers */
	const char *t = dec ? dec : text;
	char *gl = gfx == GAME_GFX_GC ? NULL : glyphApplyTable(t, gfx == GAME_GFX_ASCII ? "ascii" : "utf8");
	char *o  = gameOutConv(gl ? gl : t, col, gfx, esc);
	free(gl);
	free(dec);
	gamePut(GAME_Q_STDIO, GAME_M_OUT, o ? o : text, 0, 0, 0, NULL);	/* no memory: as it is */
	free(o);
}

bool gameDisconnected(void)
{
	if (!gameActive()) {
		return false;
	}
	s_dev  = false;						/* dev mode ends with the session */
	s_away = true;
	esp_timer_stop(s_awayTimer);
	esp_timer_start_once(s_awayTimer, (uint64_t)GAME_DISCONNECT_MS * 1000);
	return true;
}

bool gameReconnected(void)
{
	if (!gameActive() || !s_away) {
		return false;
	}
	esp_timer_stop(s_awayTimer);
	s_away = false;
	return true;
}

void gameEnd(gameStop_t reason)
{
	if (!gameActive() || gameIsCaller()) {
		return;
	}
	if (s_state == GS_RUNNING) {
		gameStop(reason);
	}
	if (xSemaphoreTake(s_exit, pdMS_TO_TICKS(GAME_STOP_GRACE_MS)) == pdTRUE) {
		return;						/* it returned and cleaned up */
	}
	xSemaphoreTake(s_endLock, portMAX_DELAY);
	if (s_task) {						/* still in gameMain: delete it */
		ESP_LOGW(TAG, "engine did not return within %d ms: deleted", GAME_STOP_GRACE_MS);
		vTaskDelete(s_task);
		s_task = NULL;
		gameFinish(reason);
	}
	xSemaphoreGive(s_endLock);
}

const char *gameScript(const char *name, const char *p, size_t len)
{
	return gameActive() ? scriptRamSet(name, p, len) : "no engine";
}

const char *gameScriptFile(const char *name, const char *file)
{
	return gameActive() ? scriptRamFile(name, file) : "no engine";
}

bool gameIntercept(const char *line)
{
	if (!gameIsCaller()) {
		return false;
	}
	char w1[16] = "", w2[16] = "";
	sscanf(line, "%15s %15s", w1, w2);
	gameStop_t r;
	if (!strcasecmp(w1, "UI") && w2[0] && strcasecmp(w2, "DEFAULT") && strcasecmp(w2, "EVENTS") &&
	    strcasecmp(w2, "HINT")) {
		r = GAME_STOP_UI_SWITCH;
	} else if (!strcasecmp(w1, "FILES") && (!w2[0] || !strcasecmp(w2, "WEB"))) {
		r = GAME_STOP_DISK;
	} else if (!strcasecmp(w1, "REBOOT")) {
		r = GAME_STOP_REBOOT;
	} else {
		return false;
	}
	snprintf(s_after, sizeof(s_after), "%s", line);	/* after the engine has gone */
	gameStop(r);
	return true;
}

/* ================= Engine side (game.h) ================= */

void gameNow(gameTime_t *t)
{
	char           base[20];
	struct timeval tv;
	int64_t        up = esp_timer_get_time() / 1000;
	gettimeofday(&tv, NULL);
	t->ms   = (uint64_t)up;
	t->real = tv.tv_sec >= 1577836800;			/* 2020: the clock is set */
	sysTimestamp(base, sizeof(base));
	unsigned ms = t->real ? (unsigned)(tv.tv_usec / 1000) % 1000u : (unsigned)(up % 1000);
	snprintf(t->ts, sizeof(t->ts), "%.19s.%03u", base, ms % 1000u);
}

void gameStop(gameStop_t reason)
{
	if (s_state != GS_RUNNING) {
		return;
	}
	s_state = GS_STOPPING;
	gamePut(GAME_Q_RT, GAME_M_STOP, "", 0, 0, reason, NULL);
}

gameQueue_t gameGet(gameQueue_t mask, gameMsg_t *m, int timeoutMs)
{
	if (s_cmdOpen) {
		gameReply("ERR no reply");			/* the last COMMAND was not answered */
	}
	free(s_cur);
	s_cur = NULL;
	int64_t end = timeoutMs > 0 ? esp_timer_get_time() / 1000 + timeoutMs : 0;
	for (;;) {
		xSemaphoreTake(s_lock, portMAX_DELAY);
		gameQueue_t q = gqTake(mask, m, &s_cur);
		s_waitMask = q ? GAME_Q_NONE : mask;
		xSemaphoreGive(s_lock);
		if (q) {
			if (m->type == GAME_M_COMMAND) {
				s_cmdOpenId = (uint32_t)m->n;
				s_cmdOpen   = true;
			}
			return q;
		}
		if (timeoutMs == 0) {
			return GAME_Q_NONE;
		}
		TickType_t wait = portMAX_DELAY;
		if (timeoutMs > 0) {
			int64_t left = end - esp_timer_get_time() / 1000;
			if (left <= 0) {
				return GAME_Q_NONE;
			}
			wait = pdMS_TO_TICKS(left) ? pdMS_TO_TICKS(left) : 1;
		}
		xSemaphoreTake(s_sig, wait);
	}
}

void gameQEnable(gameQueue_t mask, bool on)
{
	xSemaphoreTake(s_lock, portMAX_DELAY);
	gqEnable(mask, on);
	xSemaphoreGive(s_lock);
}

void gameQueueInput(const gameMsg_t *m)
{
	xSemaphoreTake(s_lock, portMAX_DELAY);
	gqPut(GAME_Q_INPUT, m->type, m->text, m->n, m->cnt, m->reason, NULL, &m->t);
	xSemaphoreGive(s_lock);
	xSemaphoreGive(s_sig);
}

/* gameCmd: collect the error; the user's reply, or the client (not "OK"). */
static void gameCmdReply(const char *text)
{
	if (strncmp(text, "ERR ", 4) == 0) {
		snprintf(s_cmdErr, sizeof(s_cmdErr), "%s", text + 4);
		char *nl = strchr(s_cmdErr, '\n');
		if (nl) {
			*nl = '\0';
		}
	}
	if (s_cmdUser) {
		s_cmdUser(text);
	} else if (strcmp(text, "OK\n") != 0) {
		uiSendText(text);
	}
}

const char *gameCmd(const char *line, void (*reply)(const char *text))
{
	if (gameIntercept(line)) {
		if (reply) {
			reply("OK\n");
		}
		return NULL;
	}
	s_cmdErr[0] = '\0';
	s_cmdUser   = reply;
	cmdExecute(line, gameCmdReply);
	s_cmdUser = NULL;
	return s_cmdErr[0] ? s_cmdErr : NULL;
}

/* PRINT-style output: text (made by conv) framed line by line, then sent. */
static void gameSend(const char *text, int mode)
{
	size_t cap = strlen(text) * 4 + 2;
	char  *o   = malloc(cap);
	if (!o) {
		uiSendText(text);
		return;
	}
	const char *e = mode == 0 ? (snprintf(o, cap, "%s", text), NULL)
	              : mode == 1 ? ansiUnescape(text, o, cap)
	              :             ansiPrintg(text, o, cap, true);
	if (e) {
		snprintf(o, cap, "%s", text);			/* bad escape: as it is */
	}
	size_t fl = ansiFrame(o, ANSI_NONE, ANSI_NONE, NULL, 0);
	char  *f  = malloc(fl + 1);
	if (f) {
		ansiFrame(o, ANSI_NONE, ANSI_NONE, f, fl + 1);
		uiSendText(f);
		free(f);
	} else {
		uiSendText(o);
	}
	free(o);
}

void gprintRaw(const char *text)
{
	uiSendText(text);
}

void gprint(const char *text)
{
	gameSend(text, 1);
}

void gprintg(const char *text)
{
	gameSend(text, 2);
}

/* ================= Internals ================= */

static void gamePut(gameQueue_t q, gameMsgType_t type, const char *text, int n, int cnt, gameStop_t r,
                    void (*reply)(const char *))
{
	gameTime_t t;
	gameNow(&t);
	xSemaphoreTake(s_lock, portMAX_DELAY);
	gqPut(q, type, text, n, cnt, r, reply, &t);
	bool wake = (s_waitMask & (type == GAME_M_STOP || type == GAME_M_OVERFLOW ? GAME_Q_RT : q)) != 0;
	xSemaphoreGive(s_lock);
	if (wake) {
		xSemaphoreGive(s_sig);
	}
}

static void gameTimerTick(int n, int cnt)
{
	gamePut(GAME_Q_RT, GAME_M_TIMER, "", n, cnt, 0, NULL);
}

static void gameReply(const char *text)
{
	if (!s_cmdOpen || s_cmdOpenId != s_cmdId) {
		s_cmdOpen = false;				/* the script gave up on it */
		return;
	}
	snprintf(s_cmdReply, sizeof(s_cmdReply), "%s", text ? text : "");
	s_cmdOpen = false;
	xSemaphoreGive(s_cmdSem);
}

static void gameAwayCb(void *arg)
{
	uiRunMain(gameEndMain, GAME_STOP_SESSION);
}

/* Main task: the client did not come back - end, then the Wait screen. */
static void gameEndMain(int reason)
{
	if (s_away) {
		s_away = false;
		gameEnd((gameStop_t)reason);
		uiShowWait();
	}
}

static void gameRunAfter(int unused)
{
	char line[CMD_LINE_MAX + 1];
	snprintf(line, sizeof(line), "%s", s_after);
	s_after[0] = '\0';
	if (line[0]) {
		cmdExecute(line, uiSend);			/* UI / FILES / REBOOT the game asked for */
	}
}

/* The end of engine mode (once): input back to the UI, everything the game
 * may have changed reset. Engine task (it returned) or the task ending it. */
static void gameFinish(gameStop_t reason)
{
	ESP_LOGI(TAG, "engine mode off (reason %d)", reason);
	esp_timer_stop(s_awayTimer);
	s_away = false;
	timerEngine(NULL);					/* the engine's timers */
	if (scriptGameRun()) {
		cmdExecute("STOP NOW", gameNoReply);			/* its puzzle script */
	}
	xSemaphoreTake(s_lock, portMAX_DELAY);
	gqClear();
	for (int i = 0; i < s_nHeld; i++) {
		free(s_held[i]);
	}
	s_nHeld = 0;
	free(s_cur);
	s_cur   = NULL;
	s_state = GS_IDLE;
	xSemaphoreGive(s_lock);
	if (s_cmdOpen || uxSemaphoreGetCount(s_cmdLock) == 0) {
		snprintf(s_cmdReply, sizeof(s_cmdReply), "ERR no engine");
		s_cmdOpen = false;
		xSemaphoreGive(s_cmdSem);			/* a waiting GAME <words> */
	}
	/* what a game may have changed */
	cmdExecute("BTN RESET", gameNoReply);
	cmdExecute("SCR TR NONE NONE", gameNoReply);
	ledOff();
	lcdBacklight(nvGetInt("scr.bl"));
	lcdSetAutoUpdate(true);
	glyphSessionEnd();
	uiEventsReset();
	gameStdout(GAME_COL_NONE, GAME_GFX_UTF8, GAME_ESC_SINGLE);
	scriptRamClear();					/* one in use goes when its run ends */
	uiHintSet(s_hintSaved);					/* the UI's hint back */
	if (s_after[0]) {
		uiRunMain(gameRunAfter, 0);
	}
}

static void gameTask(void *arg)
{
	gameMain(s_argc, s_argv);
	xSemaphoreTake(s_endLock, portMAX_DELAY);
	gameStop_t r = GAME_STOP_QUIT;
	s_task = NULL;
	gameFinish(r);
	xSemaphoreGive(s_endLock);
	xSemaphoreGive(s_exit);
	vTaskDelete(NULL);
}

/* Words of buf (changed in place), "..." grouped. */
static int gameSplit(char *buf, const char *argv[], int max)
{
	int   n = 0;
	char *p = buf;
	while (*p && n < max) {
		while (*p == ' ' || *p == '\t') {
			p++;
		}
		if (!*p) {
			break;
		}
		if (*p == '"') {
			argv[n++] = ++p;
			while (*p && *p != '"') {
				p++;
			}
		} else {
			argv[n++] = p;
			while (*p && *p != ' ' && *p != '\t') {
				p++;
			}
		}
		if (*p) {
			*p++ = '\0';
		}
	}
	return n;
}

/* GAME START game [args] | GAME STOP | GAME words (to the engine) */
static const char *gameCmdGame(const char *args, cmdReply_t reply)
{
	while (*args == ' ' || *args == '\t') {
		args++;
	}
	if (strncasecmp(args, "START", 5) == 0 && (args[5] == ' ' || args[5] == '\0')) {
		if (gameActive()) {
			return "already on";
		}
		if (!uiHasClient()) {
			return "no client";
		}
		snprintf(s_args, sizeof(s_args), "%s", args + 5);
		s_argc = gameSplit(s_args, s_argv, GAME_ARGS_MAX);
		if (s_argc < 1) {
			return "usage: GAME START game [args]";
		}
		size_t l = strlen(s_argv[0]);
		if (l == 0 || l > GAME_NAME_MAX || strspn(s_argv[0], "abcdefghijklmnopqrstuvwxyz"
		                                          "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != l) {
			return "game: letters, digits, '_', '-' (max 31)";
		}
		snprintf(s_home, sizeof(s_home), "/games/%s", s_argv[0]);
		xSemaphoreTake(s_lock, portMAX_DELAY);
		gqClear();
		xSemaphoreGive(s_lock);
		xSemaphoreTake(s_exit, 0);
		s_after[0] = '\0';
		s_dev      = false;
		s_away     = false;
		gameStdout(GAME_COL_NONE, GAME_GFX_UTF8, GAME_ESC_SINGLE);
		uiHintGet(s_hintSaved, sizeof(s_hintSaved));
		scriptRamClear();				/* none left from an earlier game */
		s_cmdOpen  = false;
		s_ui       = uiActive();
		s_state    = GS_RUNNING;
		timerEngine(gameTimerTick);
		if (xTaskCreate(gameTask, "game", GAME_TASK_STACK, NULL, GAME_TASK_PRIO, &s_task) != pdPASS) {
			s_task  = NULL;
			s_state = GS_IDLE;
			timerEngine(NULL);
			return "no memory for the engine task";
		}
		ESP_LOGI(TAG, "engine mode on: %s", s_home);
		return NULL;
	}
	if (strncasecmp(args, "STOP", 4) == 0 && (args[4] == ' ' || args[4] == '\0')) {
		if (!gameActive()) {
			return "no engine";
		}
		if (gameIsCaller()) {
			gameStop(GAME_STOP_CMD);
		} else {
			gameEnd(GAME_STOP_CMD);
		}
		return NULL;
	}
	if (!*args) {
		return "usage: GAME START game [args] | GAME STOP | GAME words";
	}
	if (!gameActive() || s_state != GS_RUNNING) {
		return "no engine";
	}
	if (gameIsCaller()) {
		return "GAME words: from a script (or dev mode)";
	}
	/* GAME words: a COMMAND message; wait for the engine's answer */
	xSemaphoreTake(s_cmdLock, portMAX_DELAY);
	xSemaphoreTake(s_cmdSem, 0);
	uint32_t id = ++s_cmdId;
	s_cmdReply[0] = '\0';
	gamePut(GAME_Q_RT, GAME_M_COMMAND, args, (int)id, 0, 0, gameReply);
	bool got = xSemaphoreTake(s_cmdSem, pdMS_TO_TICKS(GAME_CMD_WAIT_MS)) == pdTRUE;
	static char ans[CMD_LINE_MAX + 2];
	snprintf(ans, sizeof(ans), "%s", got ? s_cmdReply : "ERR no reply");
	s_cmdId++;						/* a late reply is ignored */
	xSemaphoreGive(s_cmdLock);
	if (strncmp(ans, "ERR ", 4) == 0) {
		return ans + 4;
	}
	if (ans[0]) {
		size_t l = strlen(ans);
		if (ans[l - 1] != '\n') {
			ans[l]     = '\n';
			ans[l + 1] = '\0';
		}
		reply(ans);
	}
	return NULL;
}
