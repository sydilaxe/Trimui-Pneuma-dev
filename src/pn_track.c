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
#ifndef NA
#define NA .5f                         /* breath counts against a pitch: allow for as much of it as there is */
#endif
#ifndef NB
#define NB .05f
#endif
#ifndef TH
#define TH .02f
#endif
#ifndef LEAP1
#define LEAP1 6
#endif
#ifndef LEAP2
#define LEAP2 24
#endif
#ifndef LOWS
#define LOWS .08f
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
/* one sample in four is enough, once nothing is left over 6 kHz: what is there would come back as low notes that nobody plays */
#define TAPS 32
static float fir[TAPS];
void pt_start(Pt *s) { memset(s, 0, sizeof *s); float sum = 0; for (int i = 0; i < TAPS; i++) { float t = i - (TAPS - 1) * .5f, x = 6.2831853f * 4600 / 48000 * t; fir[i] = sinf(x) / x * (.5f - .5f * cosf(6.2831853f * (i + .5f) / TAPS)); sum += fir[i]; } for (int i = 0; i < TAPS; i++) fir[i] /= sum; }
#ifdef DBG
static char dbg[600];
#endif
static int multiple(float q) { float k = rintf(q); return k >= 2 && fabsf(q - k) < .035f * k; }
static void hear(Pt *s, float gate)
{
    float x[LMAX * 5 / 2 + 60], d[LMAX + 2] = {0}; const int N = sizeof x / sizeof *x; for (int i = 0; i < N; i++) x[i] = s->b[(s->w - 1 - i) & 1023];
    const float cur = s->held > 8 && s->fresh <= 0 ? s->hz : 0, cur_ = cur > 0 ? 1 / cur : 0;      /* the note that is there: its octaves need better evidence than it does, or a new attack */
    float best = 1, hz = 0; int plain = 0, A = LMIN, Z = LMAX; if (s->hi > 0) A = (int)(R / s->hi / 1.03f); if (s->lo > 0) Z = (int)(R / s->lo * 1.03f) + 1; if (A < LMIN) A = LMIN; if (Z > LMAX) Z = LMAX;
    if (s->rms > gate) {
        for (int L = LMIN - 1; L <= LMAX + 1; L++) { int W = L * 3 / 2 + 20; float a = 0, e = 1e-9f; for (int i = 0; i < W; i++) { float u = x[i], v = x[i + L], q = u - v; a += q * q; e += u * u + v * v; } d[L] = a / e; if (L >= A && L <= Z && d[L] < best) best = d[L]; }
        if (best < .16f * (s->ease > 0 ? s->ease : 1)) for (int L = A; L <= Z; L++) if (d[L] <= d[L - 1] && d[L] < d[L + 1]) {
            float c = L, m = 1, q0 = d[L - 1] - 2 * d[L] + d[L + 1], o = q0 > 1e-9f ? .5f * (d[L - 1] - d[L + 1]) / q0 : 0, low = d[L] - .25f * (d[L - 1] - d[L + 1]) * o; if (low > best + (cur > 0 && fabsf(log2f(R / c * cur_)) < .05f ? .16f : cur > 0 && multiple(R / c * cur_) ? .016f : .05f)) continue;      /* between the samples */
            c += o;
            for (int k = 2; c * (m + 1) < 60 && k < 12; k++) { int g = (int)lrintf(c * k); if (g > LMAX - 2) break; int b = g; for (int j = g - 1; j <= g + 1; j++) if (d[j] < d[b]) b = j; if (d[b] > best + .12f || d[b - 1] < d[b] || d[b + 1] < d[b]) break; float q = d[b - 1] - 2 * d[b] + d[b + 1], y = b + (q > 1e-9f ? .5f * (d[b - 1] - d[b + 1]) / q : 0); c = y / k; m = k; }     /* a short period, measured over several */
            /* how much there is at each multiple of this pitch. If nearly all of it is at every second (third ...) one, the note is that much higher. If there is
             * nothing at the pitch itself it is a chord, which repeats too, far under its notes; unless there is only one player */
            float p[21] = {0}, all = 1e-12f, w1 = 6.2831853f / c; int W = (int)(c * 2 + .5f), H = (int)(4900 * c / R); if (H > 20) H = 20; if (H < 1) H = 1; if (W > N) W = N;
            { float y[LMAX * 2 + 4], cr = cosf(3.14159265f / W * 2), ci = sinf(3.14159265f / W * 2), u = 1, v = 0; for (int i = 0; i < W; i++) { y[i] = x[i] * (.5f - .5f * u); float t = u * cr - v * ci; v = u * ci + v * cr; u = t; }
                for (int h = 1; h <= H; h++) { float k = 2 * cosf(w1 * h), g1 = 0, g2 = 0; for (int i = 0; i < W; i++) { float t = y[i] + k * g1 - g2; g2 = g1; g1 = t; } p[h] = g1 * g1 + g2 * g2 - k * g1 * g2; if (p[h] < 0) p[h] = 0; all += p[h]; } }
            int k = H < 6 ? H : 6; for (; k > 1; k--) { float q = 0; for (int h = k; h <= H; h += k) q += p[h]; float up = R * k / c, off = 1 - q / all; if (off < (cur > 0 && fabsf(log2f(up / cur)) < .05f ? .10f + NA * best : cur > 0 && multiple(up / cur) ? .008f + NB * best : TH + NA * best)) break; }
#ifdef DBG
            { char *o = dbg; o += sprintf(o, "L %.2f best %.3f d %.3f k %d W %d H %d:", c, best, d[L], k, W, H); for (int h = 1; h <= H; h++) o += sprintf(o, " %.0f", 1000 * p[h] / all); }
#endif
            if (k > 1 || p[1] > ROOT * all || (s->solo && p[1] + p[2] + p[3] > LOWS * all)) hz = R * k / c, plain = p[k] > .05f * all; else best = 1;
            if ((s->hi > 0 && hz > s->hi * 1.03f) || (s->lo > 0 && hz < s->lo / 1.03f)) hz = 0;
            break; }
    }
    s->sure = hz > 0 ? 1 - best : 0;                             /* how exactly the wave repeats: near 1 for one note, sliding or not */
    if (hz <= 0) { if (++s->miss > (s->rms > gate ? 12 : 3) + 3 * (s->firm > 0 ? s->firm : 0)) s->hz = 0, s->held = 0, s->base = 0; s->seen = 0; return; }
    s->miss = 0;
    float off = s->hz > 0 ? log2f(hz / s->hz) : 9;
    if (fabsf(off) > .045f && s->held > 8) {             /* somewhere else, after a note that had settled: is that one still there? (Not asked when the new one is a whole multiple of it: that always fits) */
        float c = R / s->hz, q = s->hz < hz ? hz / s->hz : 9.5f; int L = (int)lrintf(c); if (fabsf(q - rintf(q)) > .06f * q && L > LMIN && L < LMAX) { float a = d[L - 1], b = d[L], e = d[L + 1], t = c - L, now = b + .5f * (e - a) * t + .5f * (a - 2 * b + e) * t * t; if (now < best + .05f) hz = 0; }
        if (hz <= 0) { s->seen = 0; return; } }
    if (fabsf(off) < .045f) {
        if (s->held < 1000) s->held++; if (s->held > 16) s->base = s->hz;
        if (s->held > 6) {                                    /* settled: measured again over the last 25 ms or so, and over as many periods as fit */
            float c = R / s->hz; int m = (int)((LMAX - 4) / c); if (m < 1) m = 1; int L0 = (int)lrintf(c * m), W = N - L0 - 3, span = s->held * 32; if (W > 300) W = 300; if (W > span) W = span;
            if (L0 > 2 && W > 2 * c) { float v[5]; for (int k = 0; k < 5; k++) { float a = 0, e = 1e-9f; int L = L0 + k - 2; for (int i = 0; i < W; i++) { float u = x[i], z = x[i + L], q = u - z; a += q * q; e += u * u + z * z; } v[k] = a / e; }
                int b = 1; for (int k = 2; k < 4; k++) if (v[k] < v[b]) b = k;
                if (v[b] <= v[b - 1] && v[b] <= v[b + 1] && v[b] < .2f) { float k = v[b - 1] - 2 * v[b] + v[b + 1], y = L0 + b - 2 + (k > 1e-9f ? .5f * (v[b - 1] - v[b + 1]) / k : 0), h = R * m / y; if (fabsf(log2f(h / hz)) < .06f) hz = h; } } }
        off = fabsf(log2f(hz / s->hz)); float a = off * 25; s->hz += (hz - s->hz) * (a > .5f ? .5f : a < SLOW ? SLOW : a); s->seen = 0; }      /* small differences are noise and are smoothed; larger ones are the player's and are followed */
    else if (s->seen && fabsf(log2f(hz / s->cand)) < .03f) { int leap = s->fresh <= 0 && s->base > 0 && (multiple(hz / s->base) || multiple(s->base / hz));       /* an octave (or three, or four times) with no attack: seldom played, often misheard */
        if (++s->seen >= (leap ? plain ? LEAP1 : LEAP2 : s->flick > 1.2f ? DOUBT : s->held > 8 ? 3 : 2) + (leap ? 6 : s->held > 8 ? 4 : 1) * (s->firm > 0 ? s->firm : 0) - (s->firm < 0 && (leap || s->held > 8))) s->hz = hz, s->seen = 0, s->held = 0, s->flick += 1; }           /* a jump: believed when it is said again */
    else s->seen = 1;
    s->cand = hz;
}
static void look(Pt *s, float gate)
{
    hear(s, gate); if (s->fresh > 0) s->fresh--; s->flick *= .965f; if (s->hz <= 0) { s->out = 0; s->flick = 0; return; }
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
        s->h[s->at] = s->h[s->at + TAPS] = x; s->at = (s->at + 1) % TAPS;
        if (++s->k & 3) continue;
        x = 0; for (int j = 0; j < TAPS; j++) x += fir[j] * s->h[s->at + j]; s->b[s->w++ & 1023] = x; if (!(s->w & 31)) { s->rms = sqrtf(s->env2) * .66f; look(s, gate); }
    }
    s->rms = sqrtf(s->env2) * .66f; float b = sqrtf(s->hp2 / (s->env2 + 1e-9f)); s->bright = b > 1 ? 1 : b;
}
