/* SPDX-License-Identifier: GPL-3.0-or-later */
/* A difference function (as in YIN), each lag over the newest samples only, so that a high note needn't wait for a low one's window. */
#include "pn_track.h"
#include <math.h>
#include <string.h>
#define R 12000.f
#define LMIN 5
#define LMAX 172                       /* 70 Hz */
void pt_start(Pt *s) { memset(s, 0, sizeof *s); }
static void look(Pt *s, float gate)
{
    float x[LMAX * 5 / 2 + 60], d[LMAX + 2]; const int N = sizeof x / sizeof *x; for (int i = 0; i < N; i++) x[i] = s->b[(s->w - 1 - i) & 1023];
    float best = 1, hz = 0;
    if (s->rms > gate) {
        for (int L = LMIN - 1; L <= LMAX + 1; L++) { int W = L * 3 / 2 + 20; float a = 0, e = 1e-9f; for (int i = 0; i < W; i++) { float u = x[i], v = x[i + L], q = u - v; a += q * q; e += u * u + v * v; } d[L] = a / e; if (L >= LMIN && L <= LMAX && d[L] < best) best = d[L]; }
        if (best < .16f) for (int L = LMIN; L <= LMAX; L++) if (d[L] <= d[L - 1] && d[L] < d[L + 1]) {
            float c = L, m = 1, q0 = d[L - 1] - 2 * d[L] + d[L + 1], o = q0 > 1e-9f ? .5f * (d[L - 1] - d[L + 1]) / q0 : 0, low = d[L] - .25f * (d[L - 1] - d[L + 1]) * o; if (low > best + .05f) continue;      /* between the samples */
            c += o;
            for (int k = 2; c * (m + 1) < 60 && k < 12; k++) { int g = (int)lrintf(c * k); if (g > LMAX - 2) break; int b = g; for (int j = g - 1; j <= g + 1; j++) if (d[j] < d[b]) b = j; if (d[b] > best + .12f || d[b - 1] < d[b] || d[b + 1] < d[b]) break; float q = d[b - 1] - 2 * d[b] + d[b + 1], y = b + (q > 1e-9f ? .5f * (d[b - 1] - d[b + 1]) / q : 0); c = y / k; m = k; }     /* a short period, measured over several */
            hz = R / c; break; }
    }
    s->sure = 1 - best;
    if (hz <= 0) { if (++s->miss > (s->rms > gate ? 12 : 3)) s->hz = 0; s->seen = 0; return; }
    s->miss = 0;
    if (s->hz > 0 && fabsf(log2f(hz / s->hz)) < .045f) { s->hz += (hz - s->hz) * .5f; s->seen = 0; }
    else if (s->seen && fabsf(log2f(hz / s->cand)) < .03f) { if (++s->seen >= 2) s->hz = hz, s->seen = 0; }           /* a jump: believed when it is said twice */
    else s->seen = 1;
    s->cand = hz;
}
void pt_track(Pt *s, const float *in, int n, float gate)
{
    for (int i = 0; i < n; i++) {
        float x = in[i]; float p = x * x; s->env2 += (p - s->env2) * (p > s->env2 ? .008f : .0012f); s->hpz += (x - s->hpz) * .19f; float h = x - s->hpz; s->hp2 += (h * h - s->hp2) * .003f;       /* over 1.5 kHz */
        s->lp[0] += (x - s->lp[0]) * .42f; s->lp[1] += (s->lp[0] - s->lp[1]) * .42f;
        if (++s->k & 3) continue;
        s->b[s->w++ & 1023] = s->lp[1]; if (!(s->w & 31)) { s->rms = sqrtf(s->env2) * .66f; look(s, gate); }
    }
    s->rms = sqrtf(s->env2) * .66f; float b = sqrtf(s->hp2 / (s->env2 + 1e-9f)); s->bright = b > 1 ? 1 : b;
}
