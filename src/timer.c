#include "timer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

typedef struct {
	bool    set;		/* listed */
	bool    on;		/* running */
	int     first, rpt;
	int64_t due;		/* ms of the next tick */
} timerSlot_t;

static timerSlot_t s_ui[TIMER_MAX_UI + 1], s_script[TIMER_MAX_SCRIPT + 1], s_engine[TIMER_MAX_ENGINE + 1];
static const char *const s_names[TIMER_OWNERS] = { "ui", "script", "engine" };

static timerSlot_t *timerSlots(timerOwner_t o)
{
	return o == TIMER_UI ? s_ui : o == TIMER_SCRIPT ? s_script : s_engine;
}

int timerMax(timerOwner_t o)
{
	return o == TIMER_UI ? TIMER_MAX_UI : o == TIMER_SCRIPT ? TIMER_MAX_SCRIPT : TIMER_MAX_ENGINE;
}

/* Whole decimal lo..hi; false if not. */
static bool timerNum(const char *s, long lo, long hi, long *v)
{
	char *e;
	if (!*s) {
		return false;
	}
	long n = strtol(s, &e, 10);
	if (*e || n < lo || n > hi) {
		return false;
	}
	*v = n;
	return true;
}

/* "n:1 on:1 first:500 rpt:500 next:120[ owner:x]\n" (caller holds the lock) */
static void timerLine(timerOwner_t o, int n, bool owner, char *out, size_t sz)
{
	const timerSlot_t *t    = &timerSlots(o)[n];
	int64_t            next = t->on ? t->due - timerPortNowMs() : 0;
	snprintf(out, sz, "n:%d on:%d first:%d rpt:%d next:%lld%s%s\n", n, t->on ? 1 : 0, t->first, t->rpt,
	         (long long)(next < 0 ? 0 : next), owner ? " owner:" : "", owner ? s_names[o] : "");
}

/* Lines of o's set timers (or every owner's, with owner:) to reply. */
static void timerList(timerOwner_t o, bool all, timerReply_t reply)
{
	char line[96];
	for (int k = all ? 0 : o; k <= (all ? TIMER_OWNERS - 1 : (int)o); k++) {
		for (int n = 1; n <= timerMax(k); n++) {
			timerPortLock(true);
			bool set = timerSlots(k)[n].set;
			if (set) {
				timerLine(k, n, all, line, sizeof(line));
			}
			timerPortLock(false);
			if (set) {
				reply(line);
			}
		}
	}
}

const char *timerCmd(timerOwner_t caller, int argc, char *argv[], timerReply_t reply)
{
	static char  err[96];
	timerOwner_t o        = caller;
	bool         explicit = false;
	int          i        = 0;
	char         line[96];

	if (argc > 0) {
		for (int k = 0; k < TIMER_OWNERS; k++) {
			if (strcasecmp(argv[0], s_names[k]) == 0) {
				if (caller != TIMER_UI) {
					return "TIMER UI|SCRIPT|ENGINE: on the UI only";
				}
				o        = k;
				explicit = true;
				i        = 1;
			}
		}
	}
	if (o != caller && !timerPortActive(o)) {
		return o == TIMER_SCRIPT ? "no script" : "no engine";
	}
	int rest = argc - i;
	if (rest == 0) {
		timerList(o, caller == TIMER_UI && !explicit, reply);
		return NULL;
	}
	if (strcasecmp(argv[i], "MAX") == 0 && rest == 1) {
		if (caller == TIMER_UI && !explicit) {
			snprintf(line, sizeof(line), "ui:%d script:%d engine:%d\n", TIMER_MAX_UI, TIMER_MAX_SCRIPT, TIMER_MAX_ENGINE);
		} else {
			snprintf(line, sizeof(line), "max:%d\n", timerMax(o));
		}
		reply(line);
		return NULL;
	}
	if (strcasecmp(argv[i], "FREE") == 0 && rest <= 2) {
		long min = 1;
		if (rest == 2 && !timerNum(argv[i + 1], 1, timerMax(o), &min)) {
			snprintf(err, sizeof(err), "usage: TIMER FREE [min] (min 1..%d)", timerMax(o));
			return err;
		}
		int free = 0;
		timerPortLock(true);
		for (int n = (int)min; n <= timerMax(o) && !free; n++) {
			if (!timerSlots(o)[n].on) {
				free = n;
			}
		}
		timerPortLock(false);
		snprintf(line, sizeof(line), "n:%d\n", free);
		reply(line);
		return NULL;
	}
	long n, ms = 0, rpt = 0;
	if (!timerNum(argv[i], 1, timerMax(o), &n) || rest > 3) {
		snprintf(err, sizeof(err), "usage: TIMER [n [STOP|0|ms [msRpt]] | MAX | FREE [min]] (n 1..%d)", timerMax(o));
		return err;
	}
	if (rest == 1) {
		timerPortLock(true);
		timerLine(o, (int)n, false, line, sizeof(line));
		timerPortLock(false);
		reply(line);
		return NULL;
	}
	bool stop = (rest == 2 && (strcasecmp(argv[i + 1], "STOP") == 0 || strcmp(argv[i + 1], "0") == 0));
	if (!stop && (!timerNum(argv[i + 1], 1, TIMER_MAX_MS, &ms) ||
	              (rest == 3 && !timerNum(argv[i + 2], 0, TIMER_MAX_MS, &rpt)))) {
		return "usage: TIMER n ms [msRpt] (ms 1..86400000, msRpt 0..86400000) | TIMER n STOP|0";
	}
	timerPortStop(o, (int)n);				/* its ticks not taken yet go too */
	timerPortLock(true);
	timerSlot_t *t = &timerSlots(o)[n];
	if (stop) {
		t->on = false;
	} else {
		t->set   = true;
		t->on    = true;
		t->first = (int)ms;
		t->rpt   = (int)rpt;
		t->due   = timerPortNowMs() + ms;
	}
	timerPortLock(false);
	if (!stop) {
		timerPortStart(o, (int)n, (int)ms);
	}
	return NULL;
}

void timerClear(timerOwner_t o)
{
	for (int n = 1; n <= timerMax(o); n++) {
		timerPortStop(o, n);
	}
	timerPortLock(true);
	memset(timerSlots(o), 0, sizeof(timerSlot_t) * (timerMax(o) + 1));
	timerPortLock(false);
}

void timerFired(timerOwner_t o, int n)
{
	if ((unsigned)o >= TIMER_OWNERS || n < 1 || n > timerMax(o)) {
		return;
	}
	timerPortLock(true);
	timerSlot_t *t    = &timerSlots(o)[n];
	bool         tick = t->on;
	int          rpt  = t->rpt;
	if (tick) {
		if (rpt > 0) {
			t->due = timerPortNowMs() + rpt;
		} else {
			t->on = false;
		}
	}
	timerPortLock(false);
	if (tick && rpt > 0) {
		timerPortStart(o, n, rpt);
	}
	if (tick) {
		timerPortTick(o, n);
	}
}
