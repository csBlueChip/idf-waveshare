/*
 * demo.c - the demo game engine (0.8.0 PoC). Uses only the game API
 * (game.h) and the SD card (sd.h). Shows every part of the API:
 *   gameMain argv, gameGet on all queues, gameQEnable + gameStdout (log), gameQueueInput
 *   (button, flood), gameCmd with and without a reply collector, gprint /
 *   gprintg / gprintRaw, engine timers, events, COMMAND messages from a
 *   script (riddle.s), OVERFLOW, STOP, UI DISCONNECT / CONNECT, gameNow.
 *
 *   GAME START demo [player]      player: letters/digits (default guest)
 *
 * Files: SD:/games/demo/world.txt, scripts/riddle.s, <player>/slot.sav,
 * <player>/log.txt.
 */

#define GAME_API_VERSION_MIN 1
#include "game.h"
#include "sd.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define DEMO_DIR	SD_MOUNT_POINT "/games/demo"
#define ROOMS_MAX	8
#define ITEMS_MAX	12
#define EXITS_MAX	4
#define ID_MAX		16
#define CANDLE_TIMER	1		/* engine timer 1: the candle */
#define CANDLE_MS	20000

typedef struct {
	char id[ID_MAX], name[32], img[ID_MAX];
	char exDir[EXITS_MAX], exTo[EXITS_MAX][ID_MAX];
	int  nEx;
	char desc[400];
} room_t;

typedef struct {
	char name[ID_MAX];
	int  where;			/* room index, -1 = carried */
} item_t;

static room_t s_room[ROOMS_MAX];
static item_t s_item[ITEMS_MAX];
static int    s_nRoom, s_nItem, s_here, s_gold, s_solved;
static char   s_player[ID_MAX] = "guest";
static FILE  *s_log;
static bool   s_logBol = true;	/* the log is at the start of a line */
static int    s_logCol, s_logGfx, s_logEsc;	/* gameStdout() settings */
static char   s_text[1024];

/* ---------------- files ---------------- */

static FILE *demoOpen(const char *name, const char *mode)
{
	char path[96];
	snprintf(path, sizeof(path), "%s/%s", DEMO_DIR, name);
	sdLock();
	FILE *f = sdEnsureMounted() == ESP_OK ? fopen(path, mode) : NULL;
	sdUnlock();
	return f;
}

static void demoClose(FILE *f)
{
	sdLock();
	fclose(f);
	sdUnlock();
}

static int roomFind(const char *id)
{
	for (int i = 0; i < s_nRoom; i++) {
		if (!strcasecmp(s_room[i].id, id)) {
			return i;
		}
	}
	return -1;
}

static int itemFind(const char *name)
{
	for (int i = 0; i < s_nItem; i++) {
		if (!strcasecmp(s_item[i].name, name)) {
			return i;
		}
	}
	return -1;
}

/* world.txt: room id / name text / img name / exit dir id / item name / desc text */
static const char *worldLoad(void)
{
	FILE *f = demoOpen("world.txt", "r");
	if (!f) {
		return "no " DEMO_DIR "/world.txt";
	}
	char line[200];
	room_t *r = NULL;
	sdLock();
	while (fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\r\n")] = '\0';
		char key[8] = "", *v = line;
		if (line[0] == '#' || sscanf(line, "%7s", key) != 1) {
			continue;
		}
		v += strlen(key);
		while (*v == ' ' || *v == '\t') {
			v++;
		}
		if (!strcmp(key, "room") && s_nRoom < ROOMS_MAX) {
			r = &s_room[s_nRoom++];
			snprintf(r->id, sizeof(r->id), "%s", v);
			snprintf(r->name, sizeof(r->name), "%s", v);
		} else if (!r) {
			continue;
		} else if (!strcmp(key, "name")) {
			snprintf(r->name, sizeof(r->name), "%s", v);
		} else if (!strcmp(key, "img")) {
			snprintf(r->img, sizeof(r->img), "%s", v);
		} else if (!strcmp(key, "exit") && r->nEx < EXITS_MAX && v[0]) {
			r->exDir[r->nEx] = (char)tolower((unsigned char)v[0]);
			snprintf(r->exTo[r->nEx], ID_MAX, "%s", v[1] ? v + 2 : "");
			r->nEx++;
		} else if (!strcmp(key, "item") && s_nItem < ITEMS_MAX) {
			snprintf(s_item[s_nItem].name, ID_MAX, "%s", v);
			s_item[s_nItem++].where = (int)(r - s_room);
		} else if (!strcmp(key, "desc")) {
			size_t l = strlen(r->desc);
			snprintf(r->desc + l, sizeof(r->desc) - l, "%s%s", l ? "\n" : "", v);
		}
	}
	sdUnlock();
	demoClose(f);
	return s_nRoom ? NULL : "world.txt: no rooms";
}

static bool saveGame(void)
{
	char path[96];
	snprintf(path, sizeof(path), "%s/%s", DEMO_DIR, s_player);
	sdLock();
	mkdir(path, 0777);
	sdUnlock();
	snprintf(path, sizeof(path), "%s/slot.sav", s_player);
	FILE *f = demoOpen(path, "w");
	if (!f) {
		return false;
	}
	sdLock();
	fprintf(f, "room %s\ngold %d\nsolved %d\n", s_room[s_here].id, s_gold, s_solved);
	for (int i = 0; i < s_nItem; i++) {
		fprintf(f, "item %s %s\n", s_item[i].name, s_item[i].where < 0 ? "-" : s_room[s_item[i].where].id);
	}
	sdUnlock();
	demoClose(f);
	return true;
}

static bool loadGame(void)
{
	char path[64], line[80], a[ID_MAX], b[ID_MAX];
	snprintf(path, sizeof(path), "%s/slot.sav", s_player);
	FILE *f = demoOpen(path, "r");
	if (!f) {
		return false;
	}
	sdLock();
	while (fgets(line, sizeof(line), f)) {
		int n;
		if (sscanf(line, "room %15s", a) == 1 && roomFind(a) >= 0) {
			s_here = roomFind(a);
		} else if (sscanf(line, "gold %d", &n) == 1) {
			s_gold = n;
		} else if (sscanf(line, "solved %d", &n) == 1) {
			s_solved = n;
		} else if (sscanf(line, "item %15s %15s", a, b) == 2 && itemFind(a) >= 0) {
			s_item[itemFind(a)].where = strcmp(b, "-") ? roomFind(b) : -1;
		}
	}
	sdUnlock();
	demoClose(f);
	return true;
}

/* ---------------- output ---------------- */

static void quiet(const char *text)
{
	(void)text;			/* gameCmd reply collector: the client sees nothing */
}

static bool carrying(const char *name)
{
	int i = itemFind(name);
	return i >= 0 && s_item[i].where == -1;
}

static void look(void)
{
	room_t *r = &s_room[s_here];
	char    name[80];
	size_t  k = 0;
	for (const char *p = r->name; *p && k < sizeof(name) - 3; p++) {
		if (strchr("789456123-|#<>^v\\", *p)) {
			name[k++] = '\\';		/* PRINTG: a code character as it is */
		}
		name[k++] = *p;
	}
	name[k] = '\0';
	char bar[40];
	int  w = (int)strlen(r->name) + 2;
	memset(bar, '-', w < (int)sizeof(bar) - 1 ? w : (int)sizeof(bar) - 1);
	bar[w < (int)sizeof(bar) - 1 ? w : (int)sizeof(bar) - 1] = '\0';
	snprintf(s_text, sizeof(s_text), "\\ilc7%s9\n\\ilc| \\ily%s\\ilc |\n\\ilc1%s3\n", bar, name, bar);
	gprintg(s_text);

	if (r->img[0]) {				/* a picture, if the card has one */
		char cmd[48];
		snprintf(cmd, sizeof(cmd), "IMG %s", r->img);
		const char *err = gameCmd(cmd, quiet);
		if (err) {
			snprintf(s_text, sizeof(s_text), "\\ilk(no picture: %s)\n", err);
			gprint(s_text);
		}
	}
	size_t l = (size_t)snprintf(s_text, sizeof(s_text), "%s\n", r->desc);
	for (int i = 0; i < s_nItem; i++) {
		if (s_item[i].where == s_here && l < sizeof(s_text)) {
			l += snprintf(s_text + l, sizeof(s_text) - l, "\\ilgThere is a %s here.\\ip\n", s_item[i].name);
		}
	}
	if (l < sizeof(s_text)) {
		l += snprintf(s_text + l, sizeof(s_text) - l, "\\ilmExits:");
	}
	for (int i = 0; i < r->nEx && l < sizeof(s_text); i++) {
		l += snprintf(s_text + l, sizeof(s_text) - l, " %c", r->exDir[i]);
	}
	if (l < sizeof(s_text)) {
		snprintf(s_text + l, sizeof(s_text) - l, "\\ip\n");
	}
	gprint(s_text);
}

static void say(const char *text)		/* text may be s_text */
{
	char line[256];
	snprintf(line, sizeof(line), "%s\n", text);
	gprintRaw(line);
}

/* ---------------- commands ---------------- */

static void logSet(bool on)
{
	if (on && !s_log) {
		char path[64];
		snprintf(path, sizeof(path), "%s/log.txt", s_player);
		saveGame();				/* makes the player's folder */
		s_log = demoOpen(path, "a");
		if (!s_log) {
			say("log: cannot open the file");
			return;
		}
	} else if (!on && s_log) {
		demoClose(s_log);
		s_log = NULL;
	}
	gameQEnable(GAME_Q_STDIO, on);
	say(on ? "logging on" : "logging off");
}

static void logWrite(const gameMsg_t *m)
{
	if (!s_log) {
		return;
	}
	sdLock();
	if (m->type == GAME_M_IN) {			/* a typed line: a line of its own */
		fprintf(s_log, "%s%s < %s\n", s_logBol ? "" : "\n", m->t.ts, m->text);
		s_logBol = true;
	} else {					/* output: as sent (PRINT "..."_ has no new line) */
		for (const char *p = m->text; *p; p++) {
			if (s_logBol) {
				fprintf(s_log, "%s > ", m->t.ts);
			}
			fputc(*p, s_log);
			s_logBol = (*p == '\n');
		}
	}
	fflush(s_log);
	sdUnlock();
}

/* log colour none|ansi|ipn|ipl, log gfx utf8|ascii|gc, log esc single|double */
static void logOpt(const char *what, const char *val)
{
	static const char *const col[] = { "none", "ansi", "ipn", "ipl" }, *const gfx[] = { "utf8", "ascii", "gc" },
	                         *const esc[] = { "single", "double" };
	const char *const *names = !strcmp(what, "colour") ? col : !strcmp(what, "gfx") ? gfx : esc;
	int  n   = names == col ? 4 : names == gfx ? 3 : 2;
	int *set = names == col ? &s_logCol : names == gfx ? &s_logGfx : &s_logEsc;
	for (int i = 0; i < n; i++) {
		if (!strcasecmp(val, names[i])) {
			*set = i;
			gameStdout((gameColour_t)s_logCol, (gameGfx_t)s_logGfx, (gameEsc_t)s_logEsc);
			snprintf(s_text, sizeof(s_text), "log %s %s", what, names[i]);
			say(s_text);
			return;
		}
	}
	say("log on|off | log colour none|ansi|ipn|ipl | log gfx utf8|ascii|gc | log esc single|double");
}

static void go(char dir)
{
	room_t *r = &s_room[s_here];
	for (int i = 0; i < r->nEx; i++) {
		if (r->exDir[i] == dir && roomFind(r->exTo[i]) >= 0) {
			s_here = roomFind(r->exTo[i]);
			look();
			return;
		}
	}
	say("You cannot go that way.");
}

static void take(const char *what)
{
	int i = itemFind(what);
	if (i < 0 || s_item[i].where != s_here) {
		say("You see no such thing.");
		return;
	}
	s_item[i].where = -1;
	snprintf(s_text, sizeof(s_text), "You take the %s.", s_item[i].name);
	say(s_text);
	if (!strcasecmp(what, "candle")) {
		gameCmd("LED 40,20,0", quiet);		/* a warm glow */
		gameCmd("TIMER 1 20000 20000", quiet);	/* it flickers now and then */
	}
}

static void drop(const char *what)
{
	int i = itemFind(what);
	if (i < 0 || s_item[i].where != -1) {
		say("You are not carrying that.");
		return;
	}
	s_item[i].where = s_here;
	snprintf(s_text, sizeof(s_text), "You drop the %s.", s_item[i].name);
	say(s_text);
	if (!strcasecmp(what, "candle")) {
		gameCmd("LED 0,0,0", quiet);
		gameCmd("TIMER 1 STOP", quiet);
	}
}

static void inventory(void)
{
	size_t l = (size_t)snprintf(s_text, sizeof(s_text), "You carry:");
	int    n = 0;
	for (int i = 0; i < s_nItem && l < sizeof(s_text); i++) {
		if (s_item[i].where == -1) {
			l += snprintf(s_text + l, sizeof(s_text) - l, " %s", s_item[i].name);
			n++;
		}
	}
	if (l < sizeof(s_text)) {
		snprintf(s_text + l, sizeof(s_text) - l, "%s (gold %d)\n", n ? "" : " nothing", s_gold);
	}
	gprintRaw(s_text);
}

static void talk(void)
{
	if (strcasecmp(s_room[s_here].id, "library")) {
		say("Nobody here wants to talk.");
		return;
	}
	const char *err = gameCmd("CALL riddle.ask", NULL);	/* the script owns the input */
	if (err) {
		snprintf(s_text, sizeof(s_text), "The sphinx is busy (%s).", err);
		say(s_text);
	}
}

static void showTime(void)
{
	gameTime_t t;
	gameNow(&t);
	snprintf(s_text, sizeof(s_text), "time %s (%s), up %llu ms\n", t.ts, t.real ? "real" : "uptime",
	         (unsigned long long)t.ms);
	gprintRaw(s_text);
}

static void flood(void)
{
	gameMsg_t m = { .type = GAME_M_INPUT, .text = "wait", .len = 4 };
	for (int i = 0; i < 10; i++) {
		gameQueueInput(&m);			/* GAME_Q_INPUT holds 4: an OVERFLOW */
	}
	say("10 lines queued.");
}

static void help(void)
{
	gprint("\\ilyDEMO\\ip: \\ilglook n s e w take drop inv talk time save load\n"
	       "\\ilg      log on|off|colour|gfx|esc flood quit help\\ip (BTN 1 = look)\n");
}

/* One typed line. false = quit. */
static bool turn(char *line)
{
	char  w1[16] = "", w2[24] = "";
	sscanf(line, "%15s %23s", w1, w2);
	for (char *p = w1; *p; p++) {
		*p = (char)tolower((unsigned char)*p);
	}
	if (!w1[0]) {
		return true;				/* blank line */
	}
	if (!strcmp(w1, "look") || !strcmp(w1, "l")) {
		look();
	} else if (strlen(w1) == 1 && strchr("nsew", w1[0])) {
		go(w1[0]);
	} else if (!strcmp(w1, "go") && w2[0]) {
		go((char)tolower((unsigned char)w2[0]));
	} else if (!strcmp(w1, "take") || !strcmp(w1, "get")) {
		take(w2);
	} else if (!strcmp(w1, "drop")) {
		drop(w2);
	} else if (!strcmp(w1, "inv") || !strcmp(w1, "i")) {
		inventory();
	} else if (!strcmp(w1, "talk")) {
		talk();
	} else if (!strcmp(w1, "time")) {
		showTime();
	} else if (!strcmp(w1, "save")) {
		say(saveGame() ? "Saved." : "Save failed.");
	} else if (!strcmp(w1, "load")) {
		say(loadGame() ? "Loaded." : "No saved game.");
	} else if (!strcmp(w1, "log")) {
		char w3[16] = "";
		sscanf(line, "%*s %*s %15s", w3);
		if (!strcasecmp(w2, "colour") || !strcasecmp(w2, "gfx") || !strcasecmp(w2, "esc")) {
			for (char *p = w2; *p; p++) {
				*p = (char)tolower((unsigned char)*p);
			}
			logOpt(w2, w3);
		} else {
			logSet(!strcasecmp(w2, "on"));
		}
	} else if (!strcmp(w1, "flood")) {
		flood();
	} else if (!strcmp(w1, "wait")) {
		say("Time passes.");
	} else if (!strcmp(w1, "help") || !strcmp(w1, "?")) {
		help();
	} else if (!strcmp(w1, "quit")) {
		return false;
	} else {
		say("I don't understand that. (help)");
	}
	return true;
}

/* GAME <words> from a script: SET solved n | GET gold|solved | ADD gold n */
static void command(const gameMsg_t *m)
{
	char op[8] = "", key[16] = "", r[24];
	int  n = 0;
	sscanf(m->text, "%7s %15s %d", op, key, &n);
	int *v = !strcasecmp(key, "gold") ? &s_gold : !strcasecmp(key, "solved") ? &s_solved : NULL;
	if (!v) {
		m->reply("ERR GAME: SET|GET|ADD gold|solved [n]");
		return;
	}
	if (!strcasecmp(op, "SET")) {
		*v = n;
		m->reply("");
	} else if (!strcasecmp(op, "ADD")) {
		*v += n;
		snprintf(r, sizeof(r), "%d", *v);
		m->reply(r);
	} else if (!strcasecmp(op, "GET")) {
		snprintf(r, sizeof(r), "%d", *v);
		m->reply(r);
	} else {
		m->reply("ERR GAME: SET|GET|ADD gold|solved [n]");
	}
}

static void event(const gameMsg_t *m)
{
	if (!strcasecmp(m->text, "BTN 1 SHORT")) {
		gameMsg_t in = { .type = GAME_M_INPUT, .text = "look", .len = 4 };
		gameQueueInput(&in);			/* a button is a typed "look" */
	} else if (!strcasecmp(m->text, "UI DISCONNECT")) {
		saveGame();				/* in case the player does not come back */
	} else if (!strncasecmp(m->text, "UI CONNECT", 10)) {
		say("Welcome back.");
		look();
	}
}

void gameMain(int argc, const char *argv[])
{
	if (argc > 1 && argv[1][0] && strlen(argv[1]) < ID_MAX &&
	    strspn(argv[1], "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") == strlen(argv[1])) {
		snprintf(s_player, sizeof(s_player), "%s", argv[1]);
	}
	s_nRoom = s_nItem = s_here = s_gold = s_solved = 0;
	s_logCol = s_logGfx = s_logEsc = 0;
	s_logBol = true;
	memset(s_room, 0, sizeof(s_room));
	const char *err = worldLoad();
	if (err) {
		snprintf(s_text, sizeof(s_text), "ERR demo: %s\n", err);
		gprintRaw(s_text);
		return;					/* = gameStop(GAME_STOP_QUIT) */
	}
	gameCmd("BTN 1 1 0 0", quiet);			/* button 1: short presses */
	gameCmd("CLS 000000", quiet);
	snprintf(s_text, sizeof(s_text), "\\ilyDemo adventure\\ip - player %s (help for commands)\n", s_player);
	gprint(s_text);
	if (loadGame()) {
		say("Your saved game is restored.");
		if (carrying("candle")) {
			gameCmd("LED 40,20,0", quiet);
			gameCmd("TIMER 1 20000 20000", quiet);
		}
	}
	look();

	bool      playing = true;
	gameMsg_t m;
	for (;;) {
		if (gameGet(GAME_Q_ALL, &m, -1) == GAME_Q_NONE) {
			continue;
		}
		switch (m.type) {
		case GAME_M_STOP:
			saveGame();
			snprintf(s_text, sizeof(s_text), "Game saved. Goodbye%s\n",
			         m.reason == GAME_STOP_QUIT ? "." : " (stopped by the system).");
			gprintRaw(s_text);
			if (s_log) {
				demoClose(s_log);
				s_log = NULL;
			}
			return;
		case GAME_M_INPUT: {
			char *line = strdup(m.text);		/* m.text: only until the next gameGet */
			if (line && playing && !turn(line)) {
				playing = false;
				gameStop(GAME_STOP_QUIT);	/* the STOP comes back to us */
			}
			free(line);
			break;
		}
		case GAME_M_EVENT:
			event(&m);
			break;
		case GAME_M_TIMER:
			if (m.n == CANDLE_TIMER && carrying("candle")) {
				say("The candle flickers.");
			}
			break;
		case GAME_M_COMMAND:
			command(&m);
			break;
		case GAME_M_OVERFLOW:
			snprintf(s_text, sizeof(s_text), "\\ilr(the %s queue lost %d message%s)\\ip\n", m.text, m.cnt,
			         m.cnt == 1 ? "" : "s");
			gprint(s_text);
			break;
		case GAME_M_OUT:
		case GAME_M_IN:
			logWrite(&m);
			break;
		}
	}
}
