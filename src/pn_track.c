/* SPDX-License-Identifier: GPL-3.0-or-later */
/* A difference function (as in YIN), each lag over the newest samples only, so that a high note needn't wait for a low one's window. */
#include "pn_track.h"
#include <math.h>
#include <string.h>
#define R 12000.f
#define LMIN 5
#ifndef ROOT
#define ROOT .005f
#endif
#ifndef OCT
#define OCT .1f
#endif
#ifndef DOUBT
#define DOUBT 8                        /* looks a new note has to last while this ear is changing its mind */
#endif
#ifndef SOLID
#define SOLID .94f
#endif
#ifndef LEAN
#define LEAN .8f
#endif
#ifndef SLOW
#define SLOW .08f
#endif
#define LMAX 172                       /* 70 Hz */
void pt_start(Pt *s) { memset(s, 0, sizeof *s); }
static void hear(Pt *s, float gate)
{
    float x[LMAX * 5 / 2 + 60], d[LMAX + 2] = {0}; const int N = sizeof x / sizeof *x; for (int i = 0; i < N; i++) x[i] = s->b[(s->w - 1 - i) & 1023];
    float best = 1, hz = 0;
    if (s->rms > gate) {
        for (int L = LMIN - 1; L <= LMAX + 1; L++) { int W = L * 3 / 2 + 20; float a = 0, e = 1e-9f; for (int i = 0; i < W; i++) { float u = x[i], v = x[i + L], q = u - v; a += q * q; e += u * u + v * v; } d[L] = a / e; if (L >= LMIN && L <= LMAX && d[L] < best) best = d[L]; }
        if (best < .16f) for (int L = LMIN; L <= LMAX; L++) if (d[L] <= d[L - 1] && d[L] < d[L + 1]) {
            float c = L, m = 1, q0 = d[L - 1] - 2 * d[L] + d[L + 1], o = q0 > 1e-9f ? .5f * (d[L - 1] - d[L + 1]) / q0 : 0, low = d[L] - .25f * (d[L - 1] - d[L + 1]) * o; if (low > best + .05f) continue;      /* between the samples */
            c += o;
            for (int k = 2; c * (m + 1) < 60 && k < 12; k++) { int g = (int)lrintf(c * k); if (g > LMAX - 2) break; int b = g; for (int j = g - 1; j <= g + 1; j++) if (d[j] < d[b]) b = j; if (d[b] > best + .12f || d[b - 1] < d[b] || d[b + 1] < d[b]) break; float q = d[b - 1] - 2 * d[b] + d[b + 1], y = b + (q > 1e-9f ? .5f * (d[b - 1] - d[b + 1]) / q : 0); c = y / k; m = k; }     /* a short period, measured over several */
            /* what is there at one, two and three times this pitch? A chord repeats too, far under its notes, where there is no sound at all; and
             * two or three periods of a high note can match better than one, for falling between the samples less */
            float e[3], all = 1e-12f, w1 = 6.2831853f / c; int W = (int)(c * 2 + .5f); for (int i = 0; i < W; i++) all += x[i] * x[i];
            for (int h = 0; h < 3; h++) { float a = 0, b = 0; for (int i = 0; i < W; i++) { a += x[i] * cosf(w1 * (h + 1) * i); b += x[i] * sinf(w1 * (h + 1) * i); } e[h] = 2 * (a * a + b * b) / W; }
            if (e[1] > .03f * all && e[0] + e[2] < OCT * e[1]) hz = 2 * R / c; else if (e[0] > ROOT * all) hz = R / c; else if (e[2] > .5f * all) hz = 3 * R / c; else best = 1;
            break; }
    }
    s->sure = hz > 0 ? 1 - best : 0;                             /* how exactly the wave repeats: near 1 for one note, sliding or not */
    if (hz <= 0) { if (++s->miss > (s->rms > gate ? 12 : 3)) s->hz = 0, s->held = 0; s->seen = 0; return; }
    s->miss = 0;
    float off = s->hz > 0 ? log2f(hz / s->hz) : 9;
    if (fabsf(off) > .045f && s->held > 8) {             /* somewhere else, after a note that had settled: is that one still there? (Not asked when the new one is a whole multiple of it: that always fits) */
        float c = R / s->hz, q = s->hz < hz ? hz / s->hz : 9.5f; int L = (int)lrintf(c); if (fabsf(q - rintf(q)) > .06f * q && L > LMIN && L < LMAX) { float a = d[L - 1], b = d[L], e = d[L + 1], t = c - L, now = b + .5f * (e - a) * t + .5f * (a - 2 * b + e) * t * t; if (now < best + .05f) hz = 0; }
        if (hz <= 0) { s->seen = 0; return; } }
    if (fabsf(off) < .045f) {
        if (s->held < 1000) s->held++;
        if (s->held > 6) {                                    /* settled: measured again over the last 25 ms or so, and over as many periods as fit */
            float c = R / s->hz; int m = (int)((LMAX - 4) / c); if (m < 1) m = 1; int L0 = (int)lrintf(c * m), W = N - L0 - 3, span = s->held * 32; if (W > 300) W = 300; if (W > span) W = span;
            if (L0 > 2 && W > 2 * c) { float v[5]; for (int k = 0; k < 5; k++) { float a = 0, e = 1e-9f; int L = L0 + k - 2; for (int i = 0; i < W; i++) { float u = x[i], z = x[i + L], q = u - z; a += q * q; e += u * u + z * z; } v[k] = a / e; }
                int b = 1; for (int k = 2; k < 4; k++) if (v[k] < v[b]) b = k;
                if (v[b] <= v[b - 1] && v[b] <= v[b + 1] && v[b] < .2f) { float k = v[b - 1] - 2 * v[b] + v[b + 1], y = L0 + b - 2 + (k > 1e-9f ? .5f * (v[b - 1] - v[b + 1]) / k : 0), h = R * m / y; if (fabsf(log2f(h / hz)) < .06f) hz = h; } } }
        off = fabsf(log2f(hz / s->hz)); float a = off * 25; s->hz += (hz - s->hz) * (a > .5f ? .5f : a < SLOW ? SLOW : a); s->seen = 0; }      /* small differences are noise and are smoothed; larger ones are the player's and are followed */
    else if (s->seen && fabsf(log2f(hz / s->cand)) < .03f) { if (++s->seen >= (s->flick > 1.2f ? DOUBT : s->held > 8 ? 3 : 2)) s->hz = hz, s->seen = 0, s->held = 0, s->flick += 1; }           /* a jump: believed when it is said again */
    else s->seen = 1;
    s->cand = hz;
}
static void look(Pt *s, float gate)
{
    hear(s, gate); s->flick *= .965f; if (s->hz <= 0) { s->out = 0; s->flick = 0; return; }
    if (s->out <= 0) { s->out = s->hz; s->lost = 0; return; }
    if (s->flick > 1.5f) s->lost = 1; else if (s->flick < .4f) s->lost = 0;       /* to and fro, more than once in 80 ms or so */
    if (s->lost && s->sure > SOLID) s->out = fabsf(log2f(s->hz / s->out)) > .045f ? s->hz : s->out + (s->hz - s->out) * .5f;
    else if (s->lost && s->hint > 0) { if (fabsf(log2f(s->hint / s->out)) > .045f) s->out = s->hint; else s->out += (s->hint - s->out) * .15f; }        /* the surer ear says which */
    else if (s->lost) s->out += (s->hz - s->out) * .25f;                              /* neither is sure: a slide, most likely */
    else if (s->held > 20 && s->hint > 0 && fabsf(log2f(s->hint / s->hz)) < .04f && fabsf(log2f(s->out / s->hz)) < .045f) s->out += (s->hz + (s->hint - s->hz) * LEAN - s->out) * .2f;        /* settled: both together */
    else s->out = s->hz;
}
void pt_track(Pt *s, const float *in, int n, float gate)
{
    for (int i = 0; i < n; i++) {
        float x = in[i]; s->hum += (x - s->hum) * .0125f; x -= s->hum; float p = x * x; s->env2 += (p - s->env2) * (p > s->env2 ? .008f : .0012f); s->hpz += (x - s->hpz) * .19f; float h = x - s->hpz; s->hp2 += (h * h - s->hp2) * .003f;       /* over 1.5 kHz */
        s->lp[0] += (x - s->lp[0]) * .42f; s->lp[1] += (s->lp[0] - s->lp[1]) * .42f;
        if (++s->k & 3) continue;
        s->b[s->w++ & 1023] = s->lp[1]; if (!(s->w & 31)) { s->rms = sqrtf(s->env2) * .66f; look(s, gate); }
    }
    s->rms = sqrtf(s->env2) * .66f; float b = sqrtf(s->hp2 / (s->env2 + 1e-9f)); s->bright = b > 1 ? 1 : b;
}
