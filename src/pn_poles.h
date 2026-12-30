/* SPDX-License-Identifier: GPL-3.0-or-later */
/* the four-pole filter, after the CEM3372, and its kinds: from SP-1 Quartet's west.c (MIT), by the same author. For the synth's voices, and for the filter
 * that is an engine by itself */
#pragma once
#include "pn_synth.h"
/* the filter's kinds: what comes in and its four poles, added up; and how much it is turned down with resonance */
static const struct { float tap[5], comp; } kind[PF_MOUTH] = {{{0, 0, 0, 0, 1}, 0}, {{0, 0, 1, 0, 0}, .15f}, {{0, 0, 4, -8, 4}, .75f}, {{0, 2, -2, 0, 0}, .4f}, {{1, -2, 1, 0, 0}, .8f}, {{1, -4, 6, -4, 1}, .8f}, {{1, -2, 2, 0, 0}, .5f}, {{1, -4, 12, -16, 8}, .5f}};
static inline float pair(float x) { float q = x * x; if (q > 4.8f) return x > 0 ? .98f : -.98f; return x * (1 + q * (-.284298f + q * (.057817f + q * -.0047515f))); }
/* four poles, the resonance amplifier taking the difference between what goes in and what comes out: the lows stay as loud as it rises */
static inline float poles(float *z, float *qq, const float *tap, float G, float res, float in)
{
    float x = pair(in * .25f), h = 1 - G, a = G * G, q = *qq, n = res * (15 + q), d = 15 + 6 * q, t, w, y1, y2, y3; a *= a;
    t = (x - a * x - h * (((G * z[0] + z[1]) * G + z[2]) * G + z[3])) / (d + a * n); x += n * t; q = d * t * (35.f / 23); *qq = q * q; w = x;
    t = G * (x - z[0]); y1 = t + z[0]; z[0] = y1 + t; t = G * (y1 - z[1]); y2 = t + z[1]; z[1] = y2 + t; t = G * (y2 - z[2]); y3 = t + z[2]; z[2] = y3 + t; t = G * (y3 - z[3]); x = t + z[3]; z[3] = x + t;
    return 4 * (tap[0] * w + tap[1] * y1 + tap[2] * y2 + tap[3] * y3 + tap[4] * x);
}
