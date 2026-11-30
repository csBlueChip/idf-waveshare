#include "gameq.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
	gameMsg_t m;
	char     *text;		/* heap, owned */
} gqEntry_t;

typedef struct {
	gqEntry_t  *e;
	int         n, max;
	bool        on;
	const char *name;
	int         ovf;		/* index in RT of this queue's waiting OVERFLOW, -1 = none */
} gq_t;

static gqEntry_t s_rt[GAME_Q_RT_MAX], s_in[GAME_Q_INPUT_MAX], s_io[GAME_Q_STDIO_MAX];
static gq_t      s_q[GAME_QUEUES];
static uint32_t  s_seq;

static int gqIndex(gameQueue_t q)
{
	return q == GAME_Q_RT ? 0 : q == GAME_Q_INPUT ? 1 : q == GAME_Q_STDIO ? 2 : -1;
}

static char *gqDup(const char *s)
{
	size_t l = s ? strlen(s) : 0;
	char  *d = malloc(l + 1);
	if (d) {
		memcpy(d, s ? s : "", l);
		d[l] = '\0';
	}
	return d;
}

void gqInit(void)
{
	s_q[0] = (gq_t){ s_rt, 0, GAME_Q_RT_MAX, true, "realtime", -1 };
	s_q[1] = (gq_t){ s_in, 0, GAME_Q_INPUT_MAX, true, "input", -1 };
	s_q[2] = (gq_t){ s_io, 0, GAME_Q_STDIO_MAX, false, "stdio", -1 };
}

void gqEnable(gameQueue_t mask, bool on)
{
	for (int i = 0; i < GAME_QUEUES; i++) {
		if (mask & (1 << i)) {
			s_q[i].on = on;
		}
	}
}

bool gqEnabled(gameQueue_t q)
{
	int i = gqIndex(q);
	return i >= 0 && s_q[i].on;
}

int gqCount(gameQueue_t q)
{
	int i = gqIndex(q);
	return i >= 0 ? s_q[i].n : 0;
}

/* RT: the OVERFLOW indexes after entry k moved by d (insert +1 / remove -1). */
static void gqOvfShift(int k, int d)
{
	for (int i = 0; i < GAME_QUEUES; i++) {
		if (s_q[i].ovf >= k) {
			s_q[i].ovf += d;
		}
	}
}

/* Remove entry k of queue qi (its text freed if free_). */
static void gqRemove(int qi, int k, bool free_)
{
	gq_t *q = &s_q[qi];
	if (free_) {
		free(q->e[k].text);
	}
	if (qi == 0) {
		for (int i = 0; i < GAME_QUEUES; i++) {
			if (s_q[i].ovf == k) {
				s_q[i].ovf = -1;
			}
		}
		gqOvfShift(k + 1, -1);
	}
	memmove(&q->e[k], &q->e[k + 1], sizeof(q->e[0]) * (q->n - k - 1));
	q->n--;
}

/* Queue qi lost a message: count it in its OVERFLOW at the front of RT. */
static void gqOverflow(int qi)
{
	gq_t *rt = &s_q[0];
	if (s_q[qi].ovf >= 0) {
		rt->e[s_q[qi].ovf].m.cnt++;
		return;
	}
	char *t = gqDup(s_q[qi].name);
	if (!t) {
		return;
	}
	if (rt->n == rt->max) {
		gqRemove(0, rt->n - 1, true);			/* replace the last entry */
	}
	memmove(&rt->e[1], &rt->e[0], sizeof(rt->e[0]) * rt->n);
	rt->n++;
	gqOvfShift(0, 1);
	gqEntry_t *e = &rt->e[0];
	memset(e, 0, sizeof(*e));
	e->text   = t;
	e->m.q    = GAME_Q_RT;
	e->m.type = GAME_M_OVERFLOW;
	e->m.seq  = s_seq++;
	e->m.cnt  = 1;
	e->m.len  = strlen(t);
	snprintf(e->m.t.ts, sizeof(e->m.t.ts), "0");	/* t.ms 0: first */
	s_q[qi].ovf = 0;
}

void gqPut(gameQueue_t q, gameMsgType_t type, const char *text, int n, int cnt, gameStop_t reason,
           void (*reply)(const char *), const gameTime_t *t)
{
	bool critical = (type == GAME_M_STOP || type == GAME_M_OVERFLOW);
	if (critical) {
		q = GAME_Q_RT;
	}
	int qi = gqIndex(q);
	if (qi < 0 || (!s_q[qi].on && !critical)) {
		return;
	}
	gq_t *gq = &s_q[qi];
	if (gq->n == gq->max) {
		if (!critical) {
			gqOverflow(qi);
			return;
		}
		gqRemove(qi, gq->n - 1, true);			/* STOP must get in */
	}
	char *d = gqDup(text);
	if (!d) {
		gqOverflow(qi);					/* no memory: lost all the same */
		return;
	}
	int k = gq->n;						/* FIFO: the end */
	if (qi == 0) {						/* RT: by time, after equal ones */
		while (k > 0 && gq->e[k - 1].m.t.ms > t->ms) {
			k--;
		}
		memmove(&gq->e[k + 1], &gq->e[k], sizeof(gq->e[0]) * (gq->n - k));
		gqOvfShift(k, 1);
	}
	gq->n++;
	gqEntry_t *e = &gq->e[k];
	memset(e, 0, sizeof(*e));
	e->text     = d;
	e->m.q      = q;
	e->m.type   = type;
	e->m.seq    = s_seq++;
	e->m.t      = *t;
	e->m.n      = n;
	e->m.cnt    = cnt;
	e->m.reason = reason;
	e->m.reply  = reply;
	e->m.len    = strlen(d);
}

gameQueue_t gqTake(gameQueue_t mask, gameMsg_t *m, char **owned)
{
	int best = -1;
	for (int i = 0; i < GAME_QUEUES; i++) {
		if (!(mask & (1 << i)) || s_q[i].n == 0) {
			continue;
		}
		const gameMsg_t *h = &s_q[i].e[0].m;
		if (best < 0 || h->t.ms < s_q[best].e[0].m.t.ms ||
		    (h->t.ms == s_q[best].e[0].m.t.ms && h->seq < s_q[best].e[0].m.seq)) {
			best = i;
		}
	}
	if (best < 0) {
		return GAME_Q_NONE;
	}
	*m      = s_q[best].e[0].m;
	*owned  = s_q[best].e[0].text;
	m->text = *owned;
	for (int i = 0; i < GAME_QUEUES; i++) {
		if (best == 0 && s_q[i].ovf == 0) {
			s_q[i].ovf = -1;			/* its OVERFLOW is taken */
		}
	}
	gqRemove(best, 0, false);
	return m->q;
}

void gqFlush(gameQueue_t mask)
{
	for (int i = 0; i < GAME_QUEUES; i++) {
		if (!(mask & (1 << i))) {
			continue;
		}
		for (int k = s_q[i].n - 1; k >= 0; k--) {
			gameMsgType_t ty = s_q[i].e[k].m.type;
			if (ty != GAME_M_STOP && ty != GAME_M_OVERFLOW) {
				gqRemove(i, k, true);
			}
		}
	}
}

void gqClear(void)
{
	for (int i = 0; i < GAME_QUEUES; i++) {
		while (s_q[i].n) {
			gqRemove(i, s_q[i].n - 1, true);
		}
		s_q[i].ovf = -1;
	}
	gqInit();
}
