/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "pn_grain.h"
#include <math.h>
#include <string.h>
#define SR 48000.f
#define SEG 256
static float rnd(Pg *s) { s->rng = s->rng * 1664525u + 1013904223u; return (s->rng >> 8) / 16777216.f; }
/* each half: where it is in buf, and its length less one */
static float *half(Pg *s, int k) { return s->buf + (k ? 2 * PG_LEN - (2 * PG_LEN >> k) : 0); }
#define MASK(k) ((PG_LEN >> (k)) - 1u)
float pg_seconds(float x) { return .004f * powf(1000, x); }
float pg_overlap(float x) { return .1f * powf(320, x); }
float pg_fade(float x) { return x * x; }
void pg_init(Pg *s)
{
    memset(s, 0, sizeof *s); s->rng = 99; float sum = .5f;
    for (int i = 0; i < 6; i++) { int k = 2 * i + 1; float w = .5f + .5f * cosf(3.14159265f * k / 13); s->hb[i] = sinf(1.5707963f * k) / (3.14159265f * k) * w; sum += 2 * s->hb[i]; }
    for (int i = 0; i < 6; i++) s->hb[i] *= .5f / (sum - .5f);
}
void pg_clear(Pg *s) { s->have = 0; for (int i = 0; i < PG_GRAINS; i++) s->g[i].on = 0; }
static void take(Pg *s, float x)
{
    s->buf[s->w++ & MASK(0)] = x; if (s->have < PG_LEN) s->have++;
    for (int k = 0; k < PG_HALVES - 1 && !(s->w & ((2u << k) - 1)); k++) {
        const float *b = half(s, k); unsigned m = MASK(k), c = (s->w >> k) - 12; float y = .5f * b[c & m]; for (int i = 0; i < 6; i++) y += s->hb[i] * (b[(c - 2 * i - 1) & m] + b[(c + 2 * i + 1) & m]);
        half(s, k + 1)[((s->w >> (k + 1)) - 1) & MASK(k + 1)] = y; }
}
static float within(float r) { while (r > 8.01f) r *= .5f; while (r < .0155f) r *= 2; return r; }      /* three octaves up, six down; further is brought back by octaves */
static int level(float r) { int k = (int)ceilf(log2f(r) - .6f); return k < 0 ? 0 : k > PG_HALVES - 1 ? PG_HALVES - 1 : k; }
static int margin(int k) { return (8 << k) + 8; }
/* one grain, or one under another */
static void place(Pg *s, const PgParams *P, float r, int n, float back, float vol)
{
    int i = 0, k = level(r); while (i < PG_GRAINS && s->g[i].on) i++; if (i == PG_GRAINS) return;
    float pan = .5f + (rnd(s) - .5f) * P->wide, over = pg_overlap(P->dense), f = pg_fade(P->fade), far_ = P->reach * P->reach * 240000, one = fabsf(r - 1) < 1e-3f ? expf(-far_ / 240) : 0;
    /* as loud however many there are and whatever their shape. Grains of the same moment at the same pitch add up as one sound does, others as a crowd does */
    float g = powf(6 / over, .5f + .5f * one), crowd = sqrtf(.371f / (1 - .629f * f)), same = .5f / (1 - .5f * f); if (g > 1.6f) g = 1.6f; g *= .9f * vol * (crowd + (same - crowd) * one);
    s->g[i].on = 1; s->g[i].n = n; s->g[i].at = 0; s->g[i].lv = k; s->g[i].rate = r / (1 << k); s->g[i].edge = f > 0 ? .5f * n * f < 1 ? 1 : 2 / (n * f) : 0;
    s->g[i].pos = (double)((s->w >> k) & MASK(k)) - back / (1 << k); if (s->g[i].pos < 0) s->g[i].pos += PG_LEN >> k; s->g[i].l = g * cosf(pan * 1.5707963f); s->g[i].r = g * sinf(pan * 1.5707963f);
}
static void begin(Pg *s, const PgParams *P)
{
    static const float rate[] = {1, .5f, 1.498307f, 2}; int k = P->pitch == PG_STACK ? (int)(rnd(s) * 4) & 3 : P->pitch; float by = P->semis;
    if (P->octaves > 0) by += 12 * ((int)(rnd(s) * (2 * P->octaves + 1)) - P->octaves); if (P->scatter > 0) by += 12 * P->scatter * P->scatter * (2 * rnd(s) - 1);
    float r = within(rate[k < 0 || k > 3 ? 0 : k] * (by ? powf(2, by / 12) : 1)), low = r; for (int i = 0; i < PG_SUBS; i++) if (P->sub[i] > 0) low = r / (2 << i); if (low < .0155f) low = .0155f;
    int n = (int)(SR * pg_seconds(P->size) * (.8f + .4f * rnd(s))), edge = margin(level(r)), got = s->have < PG_LEN - 8192 ? s->have : PG_LEN - 8192;
    if (r > 1 && n * (r - 1) + edge > got) { n = (int)((got - edge) / (r - 1)); if (n < 96) return; }       /* played faster it needs more than it lasts: no longer than there is sound for */
    float least = n * (r > 1 ? r - 1 : 0) + edge, most = PG_LEN - 8192 - n * (low < 1 ? 1 - low : 0), back = least + P->reach * P->reach * 240000 * rnd(s);
    if (back > most) back = most; if (back > got) back = got; if (back < least) return;     /* never past now, nor off the end while it plays */
    place(s, P, r, n, back, 1); for (int i = 0; i < PG_SUBS; i++) if (P->sub[i] > 0) place(s, P, within(r / (2 << i)), n, back, P->sub[i]);
}
void pg_process(Pg *s, const PgParams *P, const float *in, float *L, float *R, int n)
{
    float every = SR * pg_seconds(P->size) / pg_overlap(P->dense); if (every > 4 * SR) every = 4 * SR; if (P->sync) s->next = P->tick >= 0 && P->tick < n ? P->tick : 1e9f; else if (s->next > 1.4f * every) s->next = 1.4f * every;
    for (int i = 0; i < n;) {
        if (s->next <= 0 && s->amt > 0) { if (P->sync) { int c = (int)(pg_overlap(P->dense) / 4 + .5f); do begin(s, P); while (--c > 0); s->next = 1e9f; } else { begin(s, P); s->next += every * (.6f + .8f * rnd(s)); } }
        int m = n - i < SEG ? n - i : SEG; if (s->amt > 0 && s->next < m) m = s->next < 1 ? 1 : (int)ceilf(s->next);
        if (!P->hold) for (int j = 0; j < m; j++) take(s, in[i + j]);
        if (s->amt < 1e-4f && P->amount <= 0) { for (int q = 0; q < PG_GRAINS; q++) s->g[q].on = 0; s->next = s->amt = 0; i += m; continue; }
        float l[SEG], r[SEG]; memset(l, 0, m * sizeof *l); memset(r, 0, m * sizeof *r); s->next -= m;
        for (int q = 0; q < PG_GRAINS; q++) if (s->g[q].on) {
            const int k = s->g[q].lv, len = s->g[q].n; const unsigned mask = MASK(k); const float *b = half(s, k), rate = s->g[q].rate, gl = s->g[q].l, gr = s->g[q].r, edge = s->g[q].edge; double pos = s->g[q].pos; int at = s->g[q].at, z = len - at < m ? len - at : m;
            const unsigned p0 = (unsigned)pos; float f = (float)(pos - p0);        /* from here in single precision: a segment is short */
            for (int j = 0; j < z; j++, at++) {
                float t = f + j * rate; unsigned u = (unsigned)t, p = p0 + u; t -= u; float a = b[(p - 1) & mask], x = b[p & mask], c = b[(p + 1) & mask], d = b[(p + 2) & mask];
                float y = x + .5f * t * (c - a + t * (2 * a - 5 * x + 4 * c - d + t * (3 * (x - c) + d - a)));
                if (edge > 0) { float e = (at < len - at ? at + .5f : len - at - .5f) * edge; if (e < 1) y *= e * e * (3 - 2 * e); }
                l[j] += y * gl; r[j] += y * gr; }
            pos += (double)rate * z; if (pos >= PG_LEN >> k) pos -= PG_LEN >> k; s->g[q].pos = pos; s->g[q].at = at; if (at >= len) s->g[q].on = 0; }
        for (int j = 0; j < m; j++) { s->amt += (P->amount - s->amt) * .001f; L[i + j] += l[j] * s->amt; R[i + j] += r[j] * s->amt; }
        i += m;
    }
}
