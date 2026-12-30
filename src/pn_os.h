/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <math.h>
/* folding and driving make harmonics far past what 48 kHz can hold, which come back as wrong notes. So: twice the rate, and between two samples the
 * mean of the curve, not its value (antiderivatives); then what is over 24 kHz is taken out. The halving and doubling: two rows of all-passes */
static const float hb[4] = {.109106f, .361633f, .633477f, .877443f};
static inline float allp(float *z, float a, float x) { float y = a * (x - z[1]) + z[0]; z[0] = x; z[1] = y; return y; }
static inline void twice(float *z, float x, float *o) { o[0] = allp(z + 4, hb[2], allp(z, hb[0], x)); o[1] = allp(z + 6, hb[3], allp(z + 2, hb[1], x)); }
static inline float half(float *z, const float *x) { float a = allp(z + 4, hb[2], allp(z, hb[0], x[1])), b = allp(z + 6, hb[3], allp(z + 2, hb[1], x[0])); return .5f * (a + b); }
static inline float lncosh(float x) { x = fabsf(x); return x + log1pf(expf(-2 * x)) - .69314718f; }
static inline float mean_sin(float *s, float x) { float d = x - s[0], c = cosf(x), y = fabsf(d) > .02f ? (s[1] - c) / d : sinf(.5f * (x + s[0])); s[0] = x; s[1] = c; return y; }
static inline float mean_tanh(float *s, float x) { float d = x - s[0], c = lncosh(x), y = fabsf(d) > .02f ? (c - s[1]) / d : tanhf(.5f * (x + s[0])); s[0] = x; s[1] = c; return y; }
