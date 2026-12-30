/* SPDX-License-Identifier: GPL-3.0-or-later */
/* A difference function (as in YIN), each lag over the newest samples only, so that a high note needn't wait for a low one's window. */
#include "pn_track.h"
#include <math.h>
#include <stdint.h>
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
#ifndef BITS
#define BITS .2f                       /* how many more signs may differ than at the best: at this, the notes are the same as if every lag were summed */
#endif
#define KEEP .3f                       /* how unclear the note that is there may get and still be it; a new one, .16 */
#define KNEAR .06f                     /* and how much less clear than the clearest */
#define GOFF .6f                       /* and how far under the gate */
#define CLEAR .03f                     /* a new note this clear needs a look less */
#define AGAIN 32                       /* an octave over it: four for each time it is said, once off for each time it isn't, until this */
#define STILL .05f
#define FADE .6f                       /* the sound this far under what it just was: dying away */
#define LAST 80                        /* looks more an octave has to last then */
/* the note under a loud third harmonic: over how many of its periods it is looked for; how strong it has to be, beside the harmonic, by power; and beside what is next to it */
#define UW 4
#define UMIN .003f
#define UPK 3
#define LTOP 268                       /* 45 Hz, for one who plays that low; for the others 172, 70 Hz, where mains hum is under it all */
/* one sample in four is enough, once nothing is left over 6 kHz: what is there would come back as low notes that nobody plays */
#define TAPS 32
static float fir[TAPS];
void pt_start(Pt *s) { memset(s, 0, sizeof *s); float sum = 0; for (int i = 0; i < TAPS; i++) { float t = i - (TAPS - 1) * .5f, x = 6.2831853f * 4600 / 48000 * t; fir[i] = sinf(x) / x * (.5f - .5f * cosf(6.2831853f * (i + .5f) / TAPS)); sum += fir[i]; } for (int i = 0; i < TAPS; i++) fir[i] /= sum; }
#ifdef DBG
static char dbg[600];
#endif
static int multiple(float q) { float k = rintf(q); return k >= 2 && fabsf(q - k) < .035f * k; }
/* how much of x there is at f (per sample), seen over W samples */
static float at_(const float *x, int W, float f) { const float w = 6.2831853f * f, k = 2 * cosf(w), cr = cosf(6.2831853f / W), ci = sinf(6.2831853f / W); float u = 1, v = 0, a = 0, b = 0; for (int i = 0; i < W; i++) { const float t = x[i] * (.5f - .5f * u) + k * a - b, q = u * cr - v * ci; v = u * ci + v * cr; u = q; b = a; a = t; } return a * a + b * b - k * a * b; }
/* a muted reed can have a third harmonic ten times its first. So: is there a real peak at a third of what seems the note, clear of what is beside it, and as strong in
 * the newest half (the last note's is on its way out)? Then that is the note */
static int under(const float *x, int N, float c, float lag)
{
    const float full = at_(x, (int)(4 * c + .5f), 1 / c); { const int m = 3; const int W = (int)(UW * m * c + .5f); if (W > N || m * c > lag) return 1; const float g = (float)W / (int)(4 * c + .5f), p = at_(x, W, 1 / (m * c)); if (p > UMIN * g * g * full && p > UPK * (at_(x, W, .5f / (m * c)) + at_(x, W, 1.5f / (m * c))) && 4 * at_(x, W / 2, 1 / (m * c)) > .8f * p) return m; } return 1;
}
static void hear(Pt *s, float gate)
{
    const int LMAX = s->lo > 0 && s->lo < 68 ? LTOP - 1 : 172, N = LMAX * 5 / 2 + 60; float x[LTOP * 5 / 2 + 60], d[LTOP + 2] = {0}; for (int i = 0; i < N; i++) x[i] = s->b[(s->w - 1 - i) & 1023];
    const float cur = s->held > 8 && s->fresh <= 0 ? s->hz : 0, cur_ = cur > 0 ? 1 / cur : 0;      /* the note that is there: its octaves need better evidence than it does, or a new attack */
    float best = 1, hz = 0; int plain = 0, A = LMIN, Z = LMAX; if (s->hi > 0) A = (int)(R / s->hi / 1.03f); if (s->lo > 0) Z = (int)(R / s->lo * 1.03f) + 1; if (A < LMIN) A = LMIN; if (Z > LMAX) Z = LMAX;
    if (s->rms > gate * (cur > 0 ? GOFF : 1)) {
        /* first only the signs, 64 samples at a time (as bitstream autocorrelation does): how many differ, each lag from the start. Then the whole sum, but only
         * for the lags where few do, those beside them, and those of the note that is there */
        uint64_t b[(LTOP * 5 / 2 + 60) / 64 + 3] = {0}; unsigned char ask[LTOP + 6] = {0}; float bad[LTOP + 2], few = 1; for (int i = 0; i < N; i++) b[i >> 6] |= (uint64_t)(x[i] > 0) << (i & 63);
        for (int L = LMIN - 1; L <= LMAX + 1; L++) { const int W = L * 3 / 2 + 20, w = L >> 6, r = L & 63; int c = 0; for (int i = 0; i * 64 < W; i++) { uint64_t q = b[i] ^ (r ? b[i + w] >> r | b[i + w + 1] << (64 - r) : b[i + w]); if (W - i * 64 < 64) q &= (1ull << (W - i * 64)) - 1; c += __builtin_popcountll(q); } bad[L] = (float)c / W; if (L >= A && bad[L] < few) few = bad[L]; }
        for (int L = LMIN - 1; L <= LMAX + 1; L++) if (bad[L] <= few + BITS) ask[L] = 1;
        if (cur > 0) { const float c = R * cur_; for (int k = 1; k < 12 && c * k < LMAX; k++) for (int L = (int)(c * k * .97f); L <= c * k * 1.03f + 1; L++) if (L >= LMIN - 1 && L <= LMAX + 1) ask[L] = 1; }
        for (int L = LMIN - 1; L <= LMAX + 1; L++) { if (!(ask[L] || ask[L + 1] || ask[L + 2] || (L > 0 && ask[L - 1]) || (L > 1 && ask[L - 2]))) { d[L] = 1; continue; }
            int W = L * 3 / 2 + 20; float a = 0, e = 1e-9f; for (int i = 0; i < W; i++) { float u = x[i], v = x[i + L], q = u - v; a += q * q; e += u * u + v * v; } d[L] = a / e; if (L >= A && d[L] < best) best = d[L]; }        /* longer than the lowest note too: a note repeats there as well, and what only seems one doesn't */
        const float low1 = best; if (best < .16f * (s->ease > 0 ? s->ease : 1)) for (int L = A; L <= Z; L++) if (d[L] <= d[L - 1] && d[L] < d[L + 1]) {
            float c = L, m = 1, q0 = d[L - 1] - 2 * d[L] + d[L + 1], o = q0 > 1e-9f ? .5f * (d[L - 1] - d[L + 1]) / q0 : 0, low = d[L] - .25f * (d[L - 1] - d[L + 1]) * o; if (low > best + (cur > 0 && fabsf(log2f(R / c * cur_)) < .05f ? .16f : cur > 0 && multiple(R / c * cur_) ? .016f : .05f)) continue;      /* between the samples */
            c += o;
            for (int k = 2; c * (m + 1) < 60 && k < 12; k++) { int g = (int)lrintf(c * k); if (g > LMAX - 2) break; int b = g; for (int j = g - 1; j <= g + 1; j++) if (d[j] < d[b]) b = j; if (d[b] > best + .12f || d[b - 1] < d[b] || d[b + 1] < d[b]) break; float q = d[b - 1] - 2 * d[b] + d[b + 1], y = b + (q > 1e-9f ? .5f * (d[b - 1] - d[b + 1]) / q : 0); c = y / k; m = k; }     /* a short period, measured over several */
            /* how much there is at each multiple of this pitch. If nearly all of it is at every second (third ...) one, the note is that much higher. If there is
             * nothing at the pitch itself it is a chord, which repeats too, far under its notes; unless there is only one player */
            float p[21] = {0}, all = 1e-12f, w1 = 6.2831853f / c; int W = (int)(c * 2 + .5f), H = (int)(4900 * c / R); if (H > 20) H = 20; if (H < 1) H = 1; if (W > N) W = N;
            { float y[LTOP * 2 + 4], cr = cosf(3.14159265f / W * 2), ci = sinf(3.14159265f / W * 2), u = 1, v = 0; for (int i = 0; i < W; i++) { y[i] = x[i] * (.5f - .5f * u); float t = u * cr - v * ci; v = u * ci + v * cr; u = t; }
                float g[2][20] = {{0}}, k[20]; const int Q = (H + 3) & ~3; for (int h = 0; h < Q; h++) k[h] = 2 * cosf(w1 * (h + 1));                   /* side by side, for the vector unit */
                for (int i = 0; i < W; i++) { const float yi = y[i]; float *g1 = g[i & 1], *g2 = g[~i & 1]; for (int h = 0; h < Q; h++) g2[h] = yi + k[h] * g1[h] - g2[h]; }
                for (int h = 0; h < H; h++) { const float u1 = g[W & 1][h], u2 = g[~W & 1][h]; float e = u1 * u1 + u2 * u2 - k[h] * u1 * u2; p[h + 1] = e < 0 ? 0 : e; all += p[h + 1]; } }
            int k = H < 6 ? H : 6; for (; k > 1; k--) { float q = 0; for (int h = k; h <= H; h += k) q += p[h]; float up = R * k / c, off = 1 - q / all; if (off < (cur > 0 && fabsf(log2f(up / cur)) < .05f ? .10f + NA * best : cur > 0 && multiple(up / cur) ? .008f + NB * best : TH + NA * best)) break; }
#ifdef DBG
            { char *o = dbg; o += sprintf(o, "L %.2f best %.3f d %.3f k %d W %d H %d:", c, best, d[L], k, W, H); for (int h = 1; h <= H; h++) o += sprintf(o, " %.0f", 1000 * p[h] / all); }
#endif
            if (k == 1 && c < 16) { const int m = under(x, N, c, LMAX); if (m > 1) { hz = R / c / m; plain = 1; if (s->hi <= 0 || hz <= s->hi) { if (s->lo > 0 && hz < s->lo / 1.03f) hz = 0; break; } } }
            if (k > 1 || p[1] > ROOT * all || (s->solo && p[1] + p[2] + p[3] > LOWS * all)) hz = R * k / c, plain = p[k] > .05f * all; else best = 1;
            if ((s->hi > 0 && hz > s->hi * 1.03f) || (s->lo > 0 && hz < s->lo / 1.03f)) hz = 0;
            break; }
        /* nothing clear enough to be a new note: is the one that is there still in it? That needs less */
        if (hz <= 0 && cur > 0) { const float c = R * cur_; int L0 = (int)(c * .97f), L1 = (int)(c * 1.03f) + 1, b = 0; if (L0 < LMIN) L0 = LMIN; if (L1 > LMAX) L1 = LMAX; for (int L = L0; L <= L1; L++) if (d[L] <= d[L - 1] && d[L] < d[L + 1] && (!b || d[L] < d[b])) b = L;
            if (b && d[b] < KEEP * (s->ease > 0 ? s->ease : 1) && d[b] < low1 + KNEAR) { float q = d[b - 1] - 2 * d[b] + d[b + 1], h = R / (b + (q > 1e-9f ? .5f * (d[b - 1] - d[b + 1]) / q : 0)); if (fabsf(log2f(h * cur_)) < .045f) hz = h, best = d[b]; } }
    }
    s->sure = hz > 0 ? 1 - best : 0;                             /* how exactly the wave repeats: near 1 for one note, sliding or not */
    if (hz <= 0) { if (++s->miss > (s->rms > gate * GOFF ? 12 : 3) + 3 * (s->firm > 0 ? s->firm : 0)) s->hz = 0, s->held = 0, s->base = 0; s->seen = 0; return; }
    s->miss = 0;
    float off = s->hz > 0 ? log2f(hz / s->hz) : 9; const int dying = s->fresh <= 0 && s->rms < FADE * s->top;       /* a reed's first harmonic is often gone before its second: that is no octave played */
    /* an octave or a twelfth over the note that is there, not every time but again and again: with that note really there it would be rare. Breath hides which it is */
    if (s->hz > 0 && multiple(hz / s->hz)) { if (s->over && fabsf(log2f(hz / s->high)) > .03f) s->over = 0; s->high = hz; if (!dying && (s->over += 4) > AGAIN) { s->hz = hz; s->seen = s->held = s->over = 0; s->base = 0; s->cand = hz; return; } }
    else if (fabsf(off) < .045f && s->over > 0) s->over--;
    if (fabsf(off) > .045f && s->held > 8) {             /* somewhere else, after a note that had settled: is that one still there? (Not asked when the new one is a whole multiple of it: that always fits) */
        float c = R / s->hz, q = s->hz < hz ? hz / s->hz : 9.5f; int L = (int)lrintf(c); if (fabsf(q - rintf(q)) > .06f * q && L > LMIN && L < LMAX) { float a = d[L - 1], b = d[L], e = d[L + 1], t = c - L, now = b + .5f * (e - a) * t + .5f * (a - 2 * b + e) * t * t; if (now < best + STILL) hz = 0; }
        if (hz <= 0) { s->seen = 0; return; } }
    if (fabsf(off) < .045f) {
        if (s->held < 1000) s->held++; if (s->held > 16) s->base = s->hz;
        if (s->held > 6) {                                    /* settled: measured again over the last 25 ms or so, and over as many periods as fit */
            float c = R / s->hz; int m = (int)((LMAX - 4) / c); if (m < 1) m = 1; int L0 = (int)lrintf(c * m), W = N - L0 - 3, span = s->held * 32; if (W > 300) W = 300; if (W > span) W = span;
            if (L0 > 2 && W > 2 * c) { float v[5]; for (int k = 0; k < 5; k++) { float a = 0, e = 1e-9f; int L = L0 + k - 2; for (int i = 0; i < W; i++) { float u = x[i], z = x[i + L], q = u - z; a += q * q; e += u * u + z * z; } v[k] = a / e; }
                int b = 1; for (int k = 2; k < 4; k++) if (v[k] < v[b]) b = k;
                if (v[b] <= v[b - 1] && v[b] <= v[b + 1] && v[b] < .2f) { float k = v[b - 1] - 2 * v[b] + v[b + 1], y = L0 + b - 2 + (k > 1e-9f ? .5f * (v[b - 1] - v[b + 1]) / k : 0), h = R * m / y; if (fabsf(log2f(h / hz)) < .06f) hz = h; } } }
        off = fabsf(log2f(hz / s->hz)); float a = off * 25; s->hz += (hz - s->hz) * (a > .5f ? .5f : a < SLOW ? SLOW : a); s->seen = 0; }      /* small differences are noise and are smoothed; larger ones are the player's and are followed */
    else if (s->seen && fabsf(log2f(hz / s->cand)) < .03f) { int leap = s->fresh <= 0 && s->base > 0 && (multiple(hz / s->base) || multiple(s->base / hz)); const int wait = leap && dying ? LAST : 0;       /* an octave (or three, or four times) with no attack: seldom played, often misheard */
        if (++s->seen >= wait + (leap ? plain ? LEAP1 : LEAP2 : s->flick > 1.2f ? DOUBT : (s->held > 8 ? 3 : 2) - (best < CLEAR && s->held > 8)) + (leap ? 6 : s->held > 8 ? 4 : 1) * (s->firm > 0 ? s->firm : 0) - (s->firm < 0 && (leap || s->held > 8))) s->hz = hz, s->seen = 0, s->held = 0, s->flick += 1; }           /* a jump: believed when it is said again */
    else s->seen = 1;
    s->cand = hz;
}
static void look(Pt *s, float gate)
{
    s->top = s->rms > s->top ? s->rms : s->top * .985f; hear(s, gate); if (s->fresh > 0) s->fresh--; s->flick *= .965f; if (s->hz <= 0) { s->out = 0; s->flick = 0; return; }
    if (s->out <= 0) { s->out = s->hz; s->lost = 0; return; }
    if (s->flick > 1.5f) s->lost = 1; else if (s->flick < .4f) s->lost = 0;       /* to and fro, more than once in 80 ms or so */
    if (s->lost && s->sure > SOLID) s->out = fabsf(log2f(s->hz / s->out)) > .045f ? s->hz : s->out + (s->hz - s->out) * .5f;
    else if (s->lost && s->hint > 0) { if (fabsf(log2f(s->hint / s->out)) > .045f) s->out = s->hint; else s->out += (s->hint - s->out) * .15f; }        /* the surer ear says which */
    else if (s->lost && fabsf(log2f(s->hz / s->out)) < .2f) s->out += (s->hz - s->out) * .25f;                              /* neither is sure: a slide, most likely */
    else if (s->lost) { if (s->held >= 3) s->out = s->hz; }                           /* too far for one: there in one go, once it has said so again */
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
