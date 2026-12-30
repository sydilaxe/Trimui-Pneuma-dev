/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Lyra and Doom's oscillators are after LIRA-8 by Miguel Moreno (BSD); Doom's chains after DOOM_SYNTH; Frasil after FRASIL by Styves Goupil, from its design. */
#include "pn_dm48.h"
#include "pn_os.h"
#include <stdint.h>
#include <string.h>
#define SR 48000.f
#define TAU 6.2831853f
#define TONE .6f                       /* how far breath goes into the sound (the patch's Breath>Tone, as it comes) */
static inline float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static inline float rnd(DmVoice *v) { v->rng = v->rng * 1664525u + 1013904223u; return (float)(int32_t)v->rng / 2147483648.f; }
static inline float cosn(float p) { p += .25f; p -= floorf(p + .5f); float y = p * (8 - 16 * fabsf(p)); return y * (.775f + .225f * fabsf(y)); }        /* p in turns */
static inline float turn(float *p, float d) { float o = *p; *p += d; *p -= floorf(*p); return o; }
static inline float mtof(float m) { return 440 * exp2f((m - 69) / 12); }
/* Pd's own: a one-pole, a complex pole pair (band and low outputs), a cubic soft clip; and the patch's band-limited saw, n = sr / 2.5 f */
static inline float lop(float *z, float x, float f) { float c = clampf(f * TAU / SR, 0, 1); return *z += (x - *z) * c; }
typedef struct { float r, i, g; } Vcf;
static inline Vcf vcf_at(float f, float q) { float cf = f * TAU / SR, r = q > 0 ? 1 - cf / q : 0; if (r < 0) r = 0; return (Vcf){r * cosf(cf), r * sinf(cf), (2 - 2 / (q + 2)) * (1 - r)}; }
static inline float vcf(float *z, const Vcf *c, float x) { float a = z[0], b = z[1]; z[0] = c->g * x + c->r * a - c->i * b; z[1] = c->i * a + c->r * b; return z[1]; }
static inline float soft(float y) { y = clampf(y, -1.5f, 1.5f); return y - .148148f * y * y * y; }
static inline float bsaw(float *p, float d, float n) { float u = turn(p, d) + .5f; u -= floorf(u); u -= .5f; return u - .5f * cosn(clampf(u * n, -.5f, .5f) * .5f - .25f); }
static inline float tri(float x) { x -= floorf(x); return 4 * fabsf(x - .5f) - 1; }
void dm_start(DmVoice *v, unsigned seed) { memset(v, 0, sizeof *v); v->rng = seed * 7919 + 17; for (int i = 0; i < 8; i++) v->ph[i] = .5f + .5f * rnd(v); }

/* a capacitor charging, a slave oscillator locked to it, a vactrol; puffs of breath kick all three */
static void feral(DmVoice *v, float hz, float e0, float de, float tone, const float *p, float body, float *o, int n)
{
    float e1 = e0 + de * n, rise = clampf(de * 1000, 0, 1) * n, hold = powf(.9993f, n * 44100 / SR); v->z[0] = clampf(v->z[0] * hold + clampf(rise / n, 0, 1) * (1 - hold), 0, 1); float puff = v->z[0];
    if ((v->ph[5] += 2.3f * n / SR) >= 1) v->ph[5] -= 1, v->sh[0] = rnd(v);
    v->z[1] += (v->sh[0] * .12f - v->z[1]) * (1 - powf(.9997f, n)); hz = clampf(hz * exp2f((v->z[1] + .35f * puff) / 12), 1, 6000);
    float k = expf(-n / ((.03f + p[3] * p[3] * .6f) * SR)); v->z[2] = v->z[2] * k + e1 * (1 - k); float gate = clampf((e1 > .92f * v->z[2] ? e1 : .92f * v->z[2]) + .3f * puff, 0, 1);
    float w = clampf(mtof(gate * 74.4f + p[2] * 28.8f + tone * 16.8f + 16.9f) * TAU / SR, .002f, .9f), vca = gate * sqrtf(gate), dv = (vca - v->z[3]) / n, a = v->z[3], bro = e1 * (TONE * .65f + .35f), rat = fminf(p[0] * 3 + 1 + bro * p[0] * 5 + puff * 2, 7000 / hz), dt = hz / SR, cm = clampf(bro * bro, 0, 1), drv = p[1] * p[1] * 7 + 1 + bro * 2 + puff * 5; v->z[3] = vca;
    for (int i = 0; i < n; i++) {
        float f = turn(&v->ph[0], dt), x = 2 * (f + (cosn(f * .25f - .25f) - f) * cm) - 1, ra = clampf(1 - f / dt, 0, 1), rb = clampf(1 - (1 - f) / dt, 0, 1), s = f * rat; x -= rb * rb - ra * ra; s -= floorf(s); v->z[4] += ((turn(&v->ph[1], dt * .5f) < .5f ? 1 : -1) - v->z[4]) * .15f;
        float nz = rnd(v), y = x * (1 - .8f * p[0]) + (2 * s - 1) * .9f * p[0] + v->z[4] * (.25f + .8f * body) + (nz > .985f - .06f * puff ? 1.2f * puff : 0) + nz * (e0 + de * i) * .08f;
        y *= drv; y = y / (1 + 1.4f * fabsf(y) - .4f * y); v->z[5] += (y - v->z[5]) * w; v->z[6] += (v->z[5] - v->z[6]) * w; a += dv; y = v->z[6] * a; v->z[8] = y - v->z[7] + .995f * v->z[8]; v->z[7] = y; o[i] = v->z[8] * .6f; }
}
/* two saws, a folder, fewer samples, a filter */
static void volt(DmVoice *v, float hz, float e0, float de, float tone, const float *p, float body, float *o, int n)
{
    float eb = (e0 + de * n) * TONE, f = hz * exp2f(.08f * eb / 12), f2 = f * (1 + p[2] * p[2] * .02f + eb * .004f), nn = SR / (2.5f * f), F = fminf(1 + p[0] * 4 + eb * 3, 1 + 2500 / f), rate = fmaxf(800, 44100 * (1 - p[1] * .92f) * (1 - eb * .25f)) / SR; Vcf c = vcf_at(fminf(7000, 150 * exp2f(p[3] * 5.5f + eb * 3 + (tone - .5f) * 2)), 1.3f);
    for (int i = 0; i < n; i++) { float x = bsaw(&v->ph[0], f / SR, nn) + .8f * bsaw(&v->ph[1], f2 / SR, nn), y = mean_sin(v->z + 4, 3.14159265f * x * F); v->sh[1] += rate; if (v->sh[1] >= 1) v->sh[1] -= (int)v->sh[1], v->sh[0] = y; o[i] = soft(vcf(v->z, &c, v->sh[0]) + body * cosn(turn(&v->ph[2], .5f * f / SR))) * (e0 + de * i); }
}
/* sines that bloom, and breath noise ringing in two resonators */
static void halo(DmVoice *v, float hz, float e0, float de, float tone, const float *p, float body, float *o, int n)
{
    float es = v->es, d, q = 3 + p[1] * p[1] * 45, qg = .5f * sqrtf(q); v->es += (e0 + de * n - es) * (1 - expf(-TAU * 4 * n / SR)); d = (v->es - es) / n; float eb = v->es * TONE, f = hz, a[3], w = fminf(1, eb * (.4f + p[3] * 1.6f)), dw = w > 0 ? w : 0;
    a[0] = .45f * powf(dw, 1.5f - p[3]); a[1] = .3f * powf(dw, 2.2f - p[3]); a[2] = .22f * powf(dw, 3 - p[3]); const float h[3] = {2, 3 * (1 + p[0] * .004f), 4.01f * (1 + p[0] * .007f)}; Vcf c1 = vcf_at(fminf(7000, f * 2 * (1 + eb * .02f + (tone - .5f) * .1f)), q), c2 = vcf_at(fminf(7000, f * 3.01f * (1 + eb * .02f + (tone - .5f) * .1f)), q); float air = p[2] * (.15f + eb * .85f), da[3]; for (int k = 0; k < 3; k++) da[k] = (a[k] - v->z[8 + k]) / n;
    for (int i = 0; i < n; i++) { float y = cosn(turn(&v->ph[0], f / SR)), x = rnd(v) * air; for (int k = 0; k < 3; k++) v->z[8 + k] += da[k], y += v->z[8 + k] * cosn(turn(&v->ph[1 + k], f * h[k] / SR)); vcf(v->z, &c1, x); vcf(v->z + 2, &c2, x); o[i] = (y + (v->z[0] + v->z[2]) * qg + body * cosn(turn(&v->ph[5], .5f * f / SR))) * (es + d * i) * .5f; }
}
/* the note and its half, third and quarter */
static void under(DmVoice *v, float hz, float e0, float de, float tone, const float *p, float body, float *o, int n)
{
    float eb = (e0 + de * n) * TONE, f = hz * (p[3] < 1 / 3.f ? 1 : p[3] < 2 / 3.f ? .5f : .25f), w2 = p[0] * .9f + eb * .2f, w3 = p[0] * eb * .9f, w4 = p[0] * p[0] * .7f * (.3f + eb), drv = .8f + p[1] * 5 + eb * 3; Vcf c = vcf_at(fminf(6000, f * (2 + p[2] * 14 + eb * 10 + tone * 3)), 1.2f);
    for (int i = 0; i < n; i++) { float b = cosn(turn(&v->ph[1], f / 2 / SR)), y = cosn(turn(&v->ph[0], f / SR)) + w2 * b + w3 * cosn(turn(&v->ph[2], f / 3 / SR)) + w4 * cosn(turn(&v->ph[3], f / 4 / SR)); o[i] = (vcf(v->z, &c, soft(y * drv)) + b * body) * (e0 + de * i) * .6f; }
}
/* three saws and a warm filter */
static void velvet(DmVoice *v, float hz, float e0, float de, float tone, const float *p, float body, float *o, int n)
{
    float es = v->es, d; v->es += (e0 + de * n - es) * (1 - expf(-TAU * (20 - p[2] * 19.7f) * n / SR)); d = (v->es - es) / n; float eb = v->es * TONE; v->z[8] += (rnd(v) - v->z[8]) * (TAU * .7f * n / SR); float f = hz * exp2f(v->z[8] * sqrtf(n) * .75f * (.05f * eb + .01f) / 12), df = f * (p[1] * p[1] * .018f + eb * .005f), nn = SR / (2.5f * f), sub = p[3] * .6f + body, warm = 1 + p[3] * 1.5f + eb * .6f; Vcf c = vcf_at(fminf(6500, mtof(30 + p[0] * 70 + eb * 40 + (tone - .5f) * 24)), 1.3f);
    for (int i = 0; i < n; i++) { float y = bsaw(&v->ph[0], f / SR, nn) + .85f * (bsaw(&v->ph[1], (f - df) / SR, nn) + bsaw(&v->ph[2], (f + df) / SR, nn)) + sub * cosn(turn(&v->ph[3], .5f * f / SR)); o[i] = vcf(v->z + 2, &c, vcf(v->z, &c, soft(.4f * y * warm))) * (es + d * i) * 2; }
}
/* two triangles, each bending the other's phase */
static inline float cross(DmVoice *v, float f, float fb, float m, float *b)
{
    v->at = (v->at + 1) & 127; *b = tri(turn(&v->ph[1], fb / SR) + m * v->past[(v->at - 70) & 127] * .18f + 4);      /* the second hears the first 1.5 ms late, as in the patch: it is part of the sound */
    return v->past[v->at] = tri(turn(&v->ph[0], f / SR) + m * *b * .18f + 4);
}
static void lyra(DmVoice *v, float hz, float e0, float de, float tone, const float *p, float body, float *o, int n)
{
    (void)tone; float es = v->es, d; v->es += (e0 + de * n - es) * (1 - expf(-TAU * 6 * n / SR)); d = (v->es - es) / n; float eb = v->es * TONE; v->z[8] += (rnd(v) - v->z[8]) * (TAU * .5f * n / SR); float f = hz * exp2f(v->z[8] * sqrtf(n) * (.06f * eb + .02f) / 12), fb = f * (1 + p[2] * p[2] * .012f + eb * .004f), m = p[0] * p[0] * 1.4f + eb * .9f, sh = fminf(1 + p[1] * 5 + eb * 2, 1 + 2500 / f), drv = fminf(1 + p[3] * 5 + eb * 2.5f, 1 + 3000 / f), nrm = 1 / sqrtf(drv);
    for (int i = 0; i < n; i++) { float b, a = cross(v, f, fb, m, &b), y = soft(.5f * (clampf(a * sh, -1, 1) + clampf(b * sh, -1, 1)) * drv) * nrm; v->z[0] += (y - v->z[0]) * (TAU * 25 / SR); o[i] = (y - v->z[0] + body * cosn(turn(&v->ph[2], .5f * f / SR))) * (es + d * i) * .73f; }
}
/* the same pair into a dirty chain, which pushes the clean sound aside as breath grows */
static float later(const DmVoice *v, float t) { int i = (int)t; float f = t - i, a = v->line[(v->w - i) & (DM_LINE - 1)], b = v->line[(v->w - i - 1) & (DM_LINE - 1)]; return a + (b - a) * f; }
static void doom(DmVoice *v, float hz, float e0, float de, float tone, const float *p, float body, float *o, int n)
{
    float es = v->es, d; v->es += (e0 + de * n - es) * (1 - expf(-TAU * 8 * n / SR)); d = (v->es - es) / n; float eb = v->es * TONE, f = hz, fb = f * (1.004f + eb * .004f), m = p[1] * p[1] * 1.4f + eb * .9f, dirt = fminf(1, p[2] * (.35f + eb * .9f) + eb * .15f); int ch = (int)(clampf(p[0], 0, .999f) * 4); Vcf c = vcf_at(fminf(6500, 150 * exp2f(p[3] * 5.4f + eb * 1.2f + (tone - .5f))), 1);
    float N = 4 + (1 - dirt) * 60, rate = 44100 * (1 - dirt * .85f) / SR, a = 0, back = 0, len = 0; if (ch == 1) a = .35f + cosn(turn(&v->ph[4], (.15f + eb * 2.5f) * n / SR)) * (.25f + dirt * .35f); if (ch == 2) len = (23 + 2 * cosn(turn(&v->ph[4], .7f * n / SR))) * SR / 1000, back = .55f + dirt * .35f; if (ch == 3) len = clampf(2000 / f, 1.5f, 80) * SR / 1000, back = dirt * .9f;
    for (int i = 0; i < n; i++) { float b, x = cross(v, f, fb, m, &b), y; x = .5f * (x + b);
        if (ch == 0) { y = clampf(x * (1 + dirt * 30), -3, 3); y = y * (27 + y * y) / (27 + 9 * y * y); v->sh[1] += rate; if (v->sh[1] >= 1) v->sh[1] -= (int)v->sh[1], v->sh[0] = floorf(y * N + .5f) / N; y = v->sh[0] * .55f; }
        else if (ch == 1) { y = x; for (int k = 0; k < 4; k++) { float in = y; y = v->z[4 + 2 * k] - a * in + a * v->z[5 + 2 * k]; v->z[4 + 2 * k] = in; v->z[5 + 2 * k] = y; } y = soft(.6f * (x + y) * (1 + dirt * 2)) * 1.1092f; }
        else if (ch == 2) { float g = later(v, len), mx; for (int k = 0; k < 2; k++) { float in = g; g = v->z[4 + 2 * k] - .6f * in + .6f * v->z[5 + 2 * k]; v->z[4 + 2 * k] = in; v->z[5 + 2 * k] = g; } mx = x * (1 - dirt * .8f) + x * cosn(turn(&v->ph[5], 2.76f * f / SR)) * dirt * .8f; v->w = (v->w + 1) & (DM_LINE - 1); v->line[v->w] = clampf(mx + lop(&v->z[12], g, 4000) * back, -8, 8); y = (mx + .7f * g) * .6f * 1.1749f; }
        else { y = soft((x + lop(&v->z[12], later(v, len), 3000) * back) * (1 + dirt * 4)); v->w = (v->w + 1) & (DM_LINE - 1); v->line[v->w] = y; y *= .6f; }
        y = vcf(v->z, &c, x * (1 - dirt * .7f) + y * dirt); v->z[2] += (y - v->z[2]) * (TAU * 25 / SR); o[i] = (y - v->z[2] + body * cosn(turn(&v->ph[2], .5f * f / SR))) * (es + d * i) * .93f; }
}
/* a choir of saws, partials that wander, breath in tuned resonators: each adrift on its own */
static void frasil(DmVoice *v, float hz, float e0, float de, float tone, const float *p, float body, float *o, int n)
{
    static const float drift[8] = {.071f, .113f, .089f, .137f, .059f, .167f, .101f, .079f}, in_[5] = {0, .45f, .7f, .85f, .95f}; float es = v->es, d, wob[8]; v->es += (e0 + de * n - es) * (1 - expf(-TAU * 3 * n / SR)); d = (v->es - es) / n; float prs = v->es * TONE, op = prs + (tone - .5f) * 1.2f, f = hz; for (int k = 0; k < 8; k++) wob[k] = cosn(turn(&v->r[k], drift[k] * n / SR));
    float tide = .2f * cosn(turn(&v->sh[2], .025f * n / SR)) * p[2] * .3f, ce = clampf(p[3] * .8f + (p[3] - .5f) * .6f + tide + op * .5f, 0, 1), w = clampf(f * (1 + 39 * ce * ce) * TAU / SR, 0, 2.3f), a = w / (1 + w), mw = p[2] * (1 + 2 * p[2]) * 7 * .0005778f, nn = SR / (2.5f * f), fs[3], lv[5], sum = 0, opn = clampf(op * 1.4f, 0, 1);
    for (int k = 0; k < 3; k++) { int s = k == 0 ? 0 : k == 1 ? -1 : 1; fs[k] = f * (1 + s * (8 + 14 * p[2]) * .0005778f + wob[k] * mw) / SR; }
    for (int k = 0; k < 5; k++) { lv[k] = powf(k + 1, -(.3f + 2.7f * clampf(1.05f - p[3] - (p[3] - .5f) * .7f, 0, 1))); sum += lv[k] * lv[k]; } for (int k = 0; k < 5; k++) lv[k] *= .6f / sqrtf(sum) * (1 + p[2] * .7f * wob[3 + k]) * (1 - in_[k] + in_[k] * opn) * .75f;
    float q = 4 + p[1] * p[1] * 90, g0 = .5f * sqrtf(q * 220) / sqrtf(f) * 2.6f * p[1], sb = clampf(.55f + (p[3] - .5f) * .8f + op * .5f, .05f, 1), g[3] = {g0, g0 * sb, g0 * sb * sb}, l1 = 1 - p[0] * p[0], l2 = 1 - (1 - p[0]) * (1 - p[0]), sw = .75f + prs * .5f; Vcf c[3]; for (int k = 0; k < 3; k++) c[k] = vcf_at(clampf(f * (k + 1), 20, 12000), q);
    for (int i = 0; i < n; i++) { float y = 0; if (p[0] < .97f) { float x = 0; for (int k = 0; k < 3; k++) x += bsaw(&v->ph[k], fs[k], nn); v->z[6] += (x - v->z[6]) * a; y = v->z[6] * .57f * l1; } if (p[0] > .03f) { float b = turn(&v->ph[3], f / SR), x = 0; for (int k = 0; k < 5; k++) x += lv[k] * cosn(b * (k + 1)); y += x * l2; }
        if (p[1] > .02f) { float x = rnd(v); for (int k = 0; k < 3; k++) vcf(v->z + 2 * k, &c[k], x), y += v->z[2 * k] * g[k]; } o[i] = (soft(y * sw) + .6f * body * cosn(turn(&v->ph[4], .5f * f / SR))) * (es + d * i) * 1.1f; }
}
void dm_play(int kind, DmVoice *v, float hz, float e0, float e1, float tone, const float p[4], float body, float *out, int n)
{
    static void (*const play[DM_KINDS])(DmVoice *, float, float, float, float, const float *, float, float *, int) = {feral, volt, halo, under, velvet, lyra, doom, frasil}; play[kind](v, clampf(hz, 16, 9000), e0, (e1 - e0) / n, tone, p, body, out, n);
}
