/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "pn_tape.h"
void tp_next(Tape *s) { atomic_fetch_add(&s->go, 1); }
void tp_stop(Tape *s) { atomic_store(&s->stop, 1); }
int tp_load(Tape *s, const float *x, int n)
{
    if (atomic_load(&s->stop) || atomic_load(&s->go) > 0) return 0;
    if (atomic_load(&s->state) != TP_LIVE) { tp_stop(s); return 0; }
    if (n > TP_LEN) n = TP_LEN; for (int i = 0; i < n; i++) s->buf[i] = x[i];
    atomic_store(&s->ready, n); return 1;
}
#define FADE 240                       /* 5 ms at both ends, so that it goes round without a click */
void tp_run(Tape *s, float *x, int n)
{
    int st = atomic_load(&s->state), len = atomic_load(&s->len);
    if (atomic_exchange(&s->stop, 0)) st = TP_LIVE, atomic_store(&s->go, 0);
    int in = atomic_exchange(&s->ready, 0); if (in > 4 * FADE) st = TP_PLAY, len = in, s->at = 0;
    for (; atomic_load(&s->go) > 0; atomic_fetch_sub(&s->go, 1)) { if (st == TP_LIVE) st = TP_RECORD, len = 0; else if (st == TP_RECORD) st = len > 4 * FADE ? TP_PLAY : TP_LIVE, s->at = 0; else st = TP_LIVE; }
    for (int i = 0; i < n; i++) {
        if (st == TP_RECORD) { s->buf[len++] = x[i]; if (len == TP_LEN) st = TP_PLAY, s->at = 0; }      /* full: round it goes */
        else if (st == TP_PLAY) { int a = s->at, z = len - 1 - a, e = a < z ? a : z; x[i] = s->buf[a] * (e < FADE ? e / (float)FADE : 1); if (++s->at >= len) s->at = 0; } }
    const int first = st == TP_PLAY && (in > 4 * FADE || atomic_load(&s->state) != TP_PLAY); atomic_store(&s->len, len); if (first) atomic_fetch_add(&s->takes, 1); atomic_store(&s->state, st);
}
