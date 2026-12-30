/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "pn_voc.h"
#include <math.h>
#include <string.h>
#define SR 48000.f
#define K .34f                         /* bands a quarter octave apart, 90 Hz to 10 kHz or so */
#ifndef NOISE
#define NOISE .75f
#endif
static float fc(int b, float semis) { float f = 95 * powf(2, b * .2875f + semis / 12); return f > 16000 ? 16000 : f; }
static void tune(Pv *s, float semis) { s->form = semis; for (int b = 0; b < PV_BANDS; b++) { s->cg[b] = tanf(3.14159265f * fc(b, semis) / SR); s->ca[b] = 1 / (1 + s->cg[b] * (s->cg[b] + K)); } }
void pv_init(Pv *s) { memset(s, 0, sizeof *s); for (int b = 0; b < PV_BANDS; b++) { float f = fc(b, 0); s->g[b] = tanf(3.14159265f * f / SR); s->a[b] = 1 / (1 + s->g[b] * (s->g[b] + K)); float hz = f * .12f; if (hz > 60) hz = 60; if (hz < 18) hz = 18; s->k[b] = 1 - expf(-6.2832f * hz / SR); } tune(s, 0); }
void pv_process(Pv *s, const float *in, const float *car, float formant, float noise, float *out, int n)
{
    if (fabsf(formant - s->form) > .01f) tune(s, formant);
    for (int i = 0; i < n; i++) { float x = in[i] + 1e-12f, y = car[i] + 1e-12f, o = 0; s->nz += (noise - s->nz) * .01f; if (s->nz > .001f) { s->rng = s->rng * 1664525u + 1013904223u; y += ((int)s->rng / 2147483648.f * NOISE - y) * s->nz; }
        for (int b = 0; b < PV_BANDS; b++) {      /* side by side, for the vector unit */
            float v3 = x - s->m[1][b], v1 = s->a[b] * (s->m[0][b] + s->g[b] * v3), v2 = s->m[1][b] + s->g[b] * v1, q; s->m[0][b] = 2 * v1 - s->m[0][b]; s->m[1][b] = 2 * v2 - s->m[1][b]; q = K * v1;
            v3 = q - s->m[3][b]; v1 = s->a[b] * (s->m[2][b] + s->g[b] * v3); v2 = s->m[3][b] + s->g[b] * v1; s->m[2][b] = 2 * v1 - s->m[2][b]; s->m[3][b] = 2 * v2 - s->m[3][b]; q = fabsf(K * v1);
            float d = q - s->e[b]; s->e[b] += d * s->k[b] * (d > 0 ? 4 : 1);
            v3 = y - s->c[1][b]; v1 = s->ca[b] * (s->c[0][b] + s->cg[b] * v3); v2 = s->c[1][b] + s->cg[b] * v1; s->c[0][b] = 2 * v1 - s->c[0][b]; s->c[1][b] = 2 * v2 - s->c[1][b]; q = K * v1;
            v3 = q - s->c[3][b]; v1 = s->ca[b] * (s->c[2][b] + s->cg[b] * v3); v2 = s->c[3][b] + s->cg[b] * v1; s->c[2][b] = 2 * v1 - s->c[2][b]; s->c[3][b] = 2 * v2 - s->c[3][b]; o += K * v1 * s->e[b]; }
        out[i] = 10 * o; }
}
