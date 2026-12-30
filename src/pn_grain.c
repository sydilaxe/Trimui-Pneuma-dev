/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "pn_grain.h"
#include <math.h>
#include <string.h>
#define M (PG_LEN - 1)
static float rnd(Pg *s) { s->rng = s->rng * 1664525u + 1013904223u; return (s->rng >> 8) / 16777216.f; }
void pg_init(Pg *s) { memset(s, 0, sizeof *s); s->rng = 99; }
void pg_clear(Pg *s) { s->have = 0; for (int i = 0; i < PG_GRAINS; i++) s->g[i].on = 0; }
static void begin(Pg *s, const PgParams *P)
{
    static const float rate[] = {1, .5f, 1.498307f, 2}; int i = 0; while (i < PG_GRAINS && s->g[i].on) i++;
    if (i == PG_GRAINS) return;
    int n = (int)(48 * 30 * powf(500 / 30.f, P->size)); n = (int)(n * (.8f + .4f * rnd(s))); int k = P->pitch == PG_STACK ? (int)(rnd(s) * 4) & 3 : P->pitch; float r = rate[k < 0 || k > 3 ? 0 : k];
    float least = n * (r > 1 ? r - 1 : 0) + 8, most = PG_LEN - 8 - n * (r < 1 ? 1 - r : 0), back = least + P->reach * P->reach * 240000 * rnd(s); if (back > most) back = most; if (back > s->have) back = s->have; if (back < least) return;     /* never past now, nor off the end while it plays */
    float pan = rnd(s); s->g[i].on = 1; s->g[i].n = n; s->g[i].at = 0; s->g[i].rate = r; s->g[i].pos = (double)((s->w - (unsigned)back) & M); s->g[i].l = cosf(pan * 1.5707963f); s->g[i].r = sinf(pan * 1.5707963f);
}
void pg_process(Pg *s, const PgParams *P, const float *in, float *L, float *R, int n)
{
    float every = 48 * 30 * powf(500 / 30.f, P->size) / 6;                            /* six at a time */
    for (int i = 0; i < n; i++) {
        if (!P->hold) { s->buf[s->w] = in[i]; s->w = (s->w + 1) & M; if (s->have < PG_LEN) s->have++; }
        s->amt += (P->amount - s->amt) * .001f; if (s->amt < 1e-4f && P->amount <= 0) { for (int q = 0; q < PG_GRAINS; q++) s->g[q].on = 0; s->next = 0; continue; }
        if ((s->next -= 1) <= 0) { begin(s, P); s->next = every * (.6f + .8f * rnd(s)); }
        float l = 0, r = 0;
        for (int q = 0; q < PG_GRAINS; q++) if (s->g[q].on) {
            int k = (int)s->g[q].pos; float f = (float)(s->g[q].pos - k), x = s->buf[k & M] + (s->buf[(k + 1) & M] - s->buf[k & M]) * f, t = (float)s->g[q].at / s->g[q].n, w = 4 * t * (1 - t); x *= w * w;     /* a smooth bell */
            l += x * s->g[q].l; r += x * s->g[q].r; if ((s->g[q].pos += s->g[q].rate) >= PG_LEN) s->g[q].pos -= PG_LEN;
            if (++s->g[q].at >= s->g[q].n) s->g[q].on = 0; }
        L[i] += l * s->amt * .9f; R[i] += r * s->amt * .9f;
    }
}
