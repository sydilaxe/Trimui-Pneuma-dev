/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "pn_oct.h"
#include <math.h>
#include <string.h>
#define R 12000.f                      /* nothing over 5 kHz: that is 2.5 an octave down */
#define TAPS 32
#ifndef WIDE
#define WIDE 1
#endif
#define LOOK 24                        /* samples of it from one look at where the partials are to the next: 2 ms */
static float fir[TAPS], wave[1025];
void po_init(Po *s)
{
    memset(s, 0, sizeof *s); float sum = 0, f = 45; for (int i = 0; i < TAPS; i++) { float t = i - (TAPS - 1) * .5f, x = 6.2831853f * 4900 / 48000 * t; fir[i] = sinf(x) / x * (.5f - .5f * cosf(6.2831853f * (i + .5f) / TAPS)); sum += fir[i]; } for (int i = 0; i < TAPS; i++) fir[i] /= sum;
    for (int b = 0; b < PO_BANDS; b++) { float bw = 18 + .04f * f, r = expf(-3.14159265f * bw * 1.55f / R); s->g[b] = 1 - r; s->wr[b] = r * cosf(6.2831853f * f / R); s->wi[b] = r * sinf(6.2831853f * f / R); s->eq[b] = s->g[b] * 1.23f;
        f += .5f * bw; if (f > 5200) f = 5200; s->hr[0][b] = s->hr[1][b] = s->hr[2][b] = 1; s->pr[b] = 1; }
    for (int i = 0; i <= 1024; i++) wave[i] = cosf(6.2831853f * i / 1024);
}
/* the partials now: each peak has the bands down to the valleys beside it. One that has moved to the next band brings its turning along */
static void look(Po *s)
{
    int was[PO_BANDS], old = s->n, o2[PO_BANDS]; memcpy(was, s->peak, sizeof was); memcpy(o2, s->of, sizeof o2); float hr[3][PO_BANDS], hi[3][PO_BANDS]; memcpy(hr, s->hr, sizeof hr); memcpy(hi, s->hi, sizeof hi); int n = 0; float a[PO_BANDS]; memcpy(a, s->a, sizeof a); for (int i = 0; i < old; i++) a[was[i]] *= 1.12f;       /* a peak that is there stays, unless the next one is clearly higher */
    float pr[PO_BANDS], pi[PO_BANDS], turn[2][PO_BANDS], amp0[PO_BANDS]; memcpy(pr, s->pr, sizeof pr); memcpy(pi, s->pi, sizeof pi); memcpy(turn, s->turn, sizeof turn); memcpy(amp0, s->amp0, sizeof amp0); for (int b = 0; b < PO_BANDS; b++) s->amp0[b] = 0;
    for (int b = 0; b < PO_BANDS; b++) if ((!b || a[b] >= a[b - 1]) && (b == PO_BANDS - 1 || a[b] > a[b + 1]) && a[b] > 1e-7f) s->peak[n++] = b;
    if (!n) s->peak[n++] = 0; int p = 0; for (int b = 0; b < PO_BANDS; b++) { while (p < n - 1 && b > s->peak[p]) { int v = s->peak[p]; for (int q = v; q <= s->peak[p + 1]; q++) if (a[q] < a[v]) v = q; if (b > v) p++; else break; } s->of[b] = p; }
    for (int i = 0; i < n; i++) if (old) { int to = s->peak[i], from = was[o2[to]]; s->pr[to] = pr[from]; s->pi[to] = pi[from]; for (int v = 0; v < 2; v++) s->turn[v][to] = turn[v][from]; s->amp0[to] = to == from ? amp0[from] : 0; for (int o = 0; o < 3; o++) s->hr[o][s->peak[i]] = hr[o][from], s->hi[o][s->peak[i]] = hi[o][from]; }
    s->n = n;
}
void po_process(Po *s, const PoParams *P, const float *in, float *out, int n)
{
    const float *level = P->under, tone = P->tone, slide = P->glide > 0 ? 1 - expf(-3 * 4 / (48000 * P->glide)) : .02f; const int moved = P->level[0] > 0 || P->level[1] > 0 || s->sl[0] > 1e-4f || s->sl[1] > 1e-4f, under = level[0] + level[1] + level[2] + s->lev[0] + s->lev[1] + s->lev[2] > 1e-4f; float ratio[2] = {powf(2, s->st[0] / 12), powf(2, s->st[1] / 12)};
    const float c = 1 - expf(-6.2831853f * 150 * powf(33, tone) / R);
    for (int i = 0; i < n; i++) {
        s->h[s->w] = s->h[s->w + TAPS] = in[i]; s->w = (s->w + 1) % TAPS;
        if (!(++s->k & 3)) {
            float x = 1e-15f; for (int j = 0; j < TAPS; j++) x += fir[j] * s->h[s->w + j];
            for (int b = 0; b < PO_BANDS; b++) {      /* side by side, for the vector unit */
                float g = s->g[b], p = s->re[0][b], q = s->im[0][b], r = p * s->wr[b] - q * s->wi[b] + g * x, t = p * s->wi[b] + q * s->wr[b]; s->re[0][b] = r; s->im[0][b] = t;
                p = s->re[1][b]; q = s->im[1][b]; float u = p * s->wr[b] - q * s->wi[b] + s->eq[b] * r, v = p * s->wi[b] + q * s->wr[b] + s->eq[b] * t; s->re[1][b] = u; s->im[1][b] = v; s->a[b] += (u * u + v * v - s->a[b]) * .05f; }
            if (++s->look >= LOOK) s->look = 0, look(s);
            float zr[PO_BANDS] = {0}, zi[PO_BANDS] = {0}, y[3] = {0}; for (int m = 0; m < s->n; m++) for (int b = s->peak[m] - WIDE, e = s->peak[m] + WIDE; b <= e; b++) if (b >= 0 && b < PO_BANDS && s->of[b] == m) zr[m] += s->re[1][b], zi[m] += s->im[1][b];       /* only those right at the peak: further off a neighbour is in them too, and would growl */
            for (int m = 0; m < s->n; m++) { float a = sqrtf(zr[m] * zr[m] + zi[m] * zi[m]); if (a < 1e-7f) continue; float ur = zr[m] / a, ui = zi[m] / a; const int b = s->peak[m];
                if (moved) { float c = ur * s->pr[b] + ui * s->pi[b], d = ui * s->pr[b] - ur * s->pi[b]; s->pr[b] = ur; s->pi[b] = ui; s->inc[b] = atan2f(d, c) * .15915494f; s->amp[b] = a; }       /* how far it has turned since the last sample */
                if (under) for (int o = 0; o < 3; o++) { float vr, vi; if (ur >= 0) { vr = sqrtf(.5f + .5f * ur); vi = .5f * ui / vr; } else { vi = sqrtf(.5f - .5f * ur); vr = .5f * ui / vi; }      /* half the angle; of the two there are, the one that goes on from the last */
                    if (vr * s->hr[o][b] + vi * s->hi[o][b] < 0) vr = -vr, vi = -vi; s->hr[o][b] = vr; s->hi[o][b] = vi; y[o] += a * vr; ur = vr; ui = vi; } }
            if (moved) for (int v = 0; v < 2; v++) { s->st[v] += (P->shift[v] - s->st[v]) * slide; ratio[v] = powf(2, s->st[v] / 12); }
            for (int j = 0; j < 4; j++) s->mix[j] = 0; if (moved) for (int m = 0; m < s->n; m++) { const int b = s->peak[m]; float a0 = s->amp0[b], da = (s->amp[b] - a0) * .25f; for (int v = 0; v < 2; v++) { float f = s->inc[b] * ratio[v] * .25f, t = s->turn[v][b], fr = fabsf(f) * 48000, g = s->sl[v] * (fr > 14000 ? 0 : fr > 10000 ? (14000 - fr) / 4000 : 1);       /* each partial a sine of its own, at the full rate */
                    for (int j = 0; j < 4; j++) { t += f; t -= floorf(t); float p = t * 1024; int q = (int)p; s->mix[j] += g * (a0 + da * (j + 1)) * (wave[q] + (wave[q + 1] - wave[q]) * (p - q)); } s->turn[v][b] = t; } s->amp0[b] = s->amp[b]; s->amp[b] = 0; }
            s->uw = (s->uw + 1) & 15; for (int o = 0; o < 3; o++) { s->lp[o][0] += (y[o] - s->lp[o][0]) * c; s->lp[o][1] += (s->lp[o][0] - s->lp[o][1]) * c; s->up[o][s->uw] = s->up[o][s->uw + 16] = s->lp[o][1]; } }
        const int ph = s->k & 3; float r = 0; for (int o = 0; o < 3; o++) { s->lev[o] += (level[o] - s->lev[o]) * .002f; if (s->lev[o] < 1e-4f) continue; float v = 0; const float *u = s->up[o] + s->uw + 16; for (int j = 0; j < TAPS / 4; j++) v += fir[4 * j + ph] * u[-j]; r += 4 * v * s->lev[o]; }
        for (int v = 0; v < 2; v++) s->sl[v] += (P->level[v] - s->sl[v]) * .002f; out[i] += r + s->mix[ph]; }
}
