/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "pn_filt.h"
#include "pn_os.h"
#include "pn_poles.h"
#include <math.h>
#include <string.h>
#define SR 48000.f
#define LOUD 2.5f                      /* the engines are quieter than an oscillator: brought to where the circuits have their colour */
const char *const pl_models[PL_N] = {"CEM", "Moog", "Oberheim", "Serge", "Serge extended", "Synthacon", "MS-20", "diode ladder", "MFOS"};
const char *const pl_drives[PV_N] = {"soft", "preamp"};
const char *const pl_shapes[PS_N] = {"low 24", "low 12", "band", "high 12", "high 24", "notch", "phase"};
/* for each model, for each shape: itself, or what is nearest to it */
static const signed char has[PL_N][PS_N] = {{0, 1, 2, 3, 4, 5, 6}, {0, 1, 1, 1, 1, 1, 1}, {1, 1, 2, 3, 3, 5, 5}, {1, 1, 2, 3, 3, 5, 5}, {1, 1, 2, 3, 3, 5, 5}, {1, 1, 2, 3, 3, 3, 3}, {1, 1, 1, 3, 3, 3, 3}, {0, 0, 0, 0, 0, 0, 0}, {1, 1, 2, 3, 3, 5, 5}};
int pl_shape(int m, int s) { return has[m < 0 || m >= PL_N ? 0 : m][s < 0 || s >= PS_N ? 0 : s]; }
static const unsigned char cem[PS_N] = {PF_LOW, PF_SOFTLOW, PF_BAND, PF_SOFTHIGH, PF_HIGH, PF_NOTCH, PF_PHASE};
static float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
/* the octaves the cutoff goes over: the Serge's lower range goes down to where it is slower than a note */
static float base(int m) { return m == PL_LOWER ? 4 : 40; }
static float span(int m) { return m == PL_LOWER ? 12 : 8.8f; }
float pl_hz(int m, float x) { return base(m) * powf(2, span(m) * x); }
float pl_fall(float x) { return x <= 0 ? 0 : .005f * powf(1000, x); }
void pl_init(Pl *s) { memset(s, 0, sizeof *s); s->hz = 220; s->at = -99; s->ref = .01f; s->fade = 1; s->model = -1; }
static inline float soft(float x) { x = x < -3 ? -3 : x > 3 ? 3 : x; float q = x * x; return x * (27 + q) / (27 + 9 * q); }
static inline float pole(float *z, float G, float x) { float v = G * (x - *z), y = v + *z; *z = y + v; return y; }

/* four poles in a row and what comes out fed back; the input stage is what clips, and the lows go down as the resonance goes up */
static inline float moog(float *z, float G, float k, int two, float x)
{
    const float h = 1 - G, a = G * G; float u = soft((x - k * h * (((G * z[0] + z[1]) * G + z[2]) * G + z[3])) / (1 + k * a * a));
    u = pole(z, G, u); const float y = pole(z + 1, G, u); u = pole(z + 2, G, y); u = pole(z + 3, G, u); return two ? y : u;
}
/* two integrators in a loop, by the trapezium rule (Wishnick, Time-varying filters for musical applications, DAFx-14): it stays put however fast it is moved. d: how much it is damped; more: more of it past a level, as diodes across the resonance do */
static inline float svf(float *z, float g, float d, float more, int shape, float x)
{
    const float e = z[0] * z[0] - .4f; if (e > 0) d += more * e;
    const float hi = (x - (d + g) * z[0] - z[1]) / (1 + g * (d + g)), v = g * hi, b = v + z[0], w = g * b, lo = w + z[1]; z[0] = b + v; z[1] = lo + w;
    return shape == PS_LOW2 ? lo : shape == PS_BAND ? b : shape == PS_HIGH2 ? hi : lo + hi;
}
/* the same two poles, but it is the band fed back forwards through diodes: it gets louder with it, clips one side before the other, and sings by itself at the top */
static inline float steiner(float *z, float g, float k, int shape, float x)
{
    const float t = z[0] * (z[0] > 0 ? 1.5f : 1.1f); return svf(z, g, 2 - k / sqrtf(1 + t * t), 0, shape, x);
}
/* a pole, then one whose own output comes back to it, clipped */
static inline float ms(float *z, float G, float k, int high, float x)
{
    const float h = 1 - G, m = 1 / (1 - k * G * h); float y = pole(z, G, x), u;
    if (!high) { u = soft(m * (y + k * h * (z[1] - z[2]) - k * h * G * z[1])); y = pole(z + 1, G, u); pole(z + 2, G, y); return y; }
    u = soft(m * (x - y + k * h * (z[2] - G * z[1]))); y = u - pole(z + 1, G, u); pole(z + 2, G, y); return y;
}
/* four poles that lean on one another, each also fed from the next: rounder, and it takes far more feedback to sing. a, b: the row solved, once for each block */
typedef struct { float g, m[4], c[5], k; } Di;
static void di_set(Di *d, float g, float k)
{
    const float D[4] = {1 + 2 * g, 1 + 2 * g, 1 + 2 * g, 1 + g}; d->g = g; d->k = k; d->m[0] = 1 / D[0]; for (int i = 1; i < 4; i++) d->m[i] = 1 / (D[i] - g * g * d->m[i - 1]);
    float t = d->m[3]; for (int i = 3; i >= 0; i--) { d->c[i] = t; if (i) t *= g * d->m[i - 1]; } d->c[4] = g * d->c[0];
}
static inline float diode(float *z, const Di *d, float x)
{
    const float u = soft((x - d->k * (d->c[0] * z[0] + d->c[1] * z[1] + d->c[2] * z[2] + d->c[3] * z[3])) / (1 + d->k * d->c[4])), g = d->g;
    float r[4]; r[0] = (z[0] + g * u) * d->m[0]; for (int i = 1; i < 4; i++) r[i] = (z[i] + g * r[i - 1]) * d->m[i]; for (int i = 2; i >= 0; i--) r[i] += g * d->m[i] * r[i + 1];
    for (int i = 0; i < 4; i++) z[i] = 2 * r[i] - z[i];
    return r[3];
}

/* the drive: 0..1 of it is there; its input times g; made g times louder it would be g times louder, so times n. The preamp is two field-effect transistors, each
 * with a capacitor before it and one at its foot, which lets the lows through softer; the first bends one half of the wave, the second the other. Then the tone, and a
 * capacitor on the way out. Laid out as such pedals are; the values are chosen by ear and by measuring, not one pedal's */
static inline float drive(float px[2][2], float *cap, int kind, float wet, float g, float n, float tone, float x)
{
    float y; if (kind == PV_SOFT) y = mean_tanh(px[0], g * x);
    else {
        cap[0] += .0098f * (x - cap[0]); y = mean_tanh(px[0], .35f - g * (x - .55f * cap[0])) - .33638f;             /* 150 Hz */
        cap[1] += .0026f * (y - cap[1]); y = mean_tanh(px[1], .5f - (1 + .12f * g) * (y - cap[1])) - .46212f;          /* 40 Hz */
        cap[2] += .0008f * (y - cap[2]); y -= cap[2];
    }
    cap[3] += tone * (y - cap[3]); return x + (n * cap[3] - x) * wet;
}
void pl_process(Pl *s, const PlParams *P, const float *key, float level, float hz, int on, int hit, float *l, float *r, int n)
{
    const int M = P->model < 0 || P->model >= PL_N ? 0 : P->model, S = pl_shape(M, P->shape), V = P->kind == PV_PREAMP, A = P->after != 0; if (s->model < 0) s->model = M, s->shape = S, s->kind = V, s->after = A, s->tn = P->tone, s->vl = P->level;
    if (hit || (on && !s->on)) s->stage = 1;
    s->on = on; if (hz > 20) s->hz = hz;
    float *ch[2] = {l, r};
    for (int i = 0; i < n; i += 16) {
        const int k = n - i < 16 ? n - i : 16; const float smooth = 1 - expf(-k / (SR * .004f)), u = k / SR;
        /* the follower: against the loudest of the last while, so that a quiet mic opens it as far as a loud one */
        if (key) { float p = 0; for (int j = 0; j < k; j++) { float a = fabsf(key[i + j]); if (a > p) p = a; } s->peak *= expf(-u / .04f); if (p > s->peak) s->peak = p;
            if (s->peak > s->ref) s->ref += (s->peak - s->ref) * .1f; else s->ref += (.01f - s->ref) * u / 12; level = 1 + 20 * log10f(s->peak / s->ref + 1e-6f) / 34; }
        { float to = clampf(level, 0, 1), t = to > s->fol ? py_rise(P->up) : pl_fall(P->down); s->fol += (to - s->fol) * (t > 0 ? 1 - expf(-2.3f * u / t) : 1); }
        if (!on) s->env *= expf(-u / py_fall(P->release)); else if (s->stage) { s->env += P->attack > 0 ? u / py_rise(P->attack) : 1; if (s->env >= 1) s->env = 1, s->stage = 0; } else s->env = P->sustain + (s->env - P->sustain) * expf(-u / py_fall(P->decay));
        s->dr += (P->drive - s->dr) * smooth; s->rs += (P->res - s->rs) * smooth; s->tn += (P->tone - s->tn) * smooth; s->vl += (P->level - s->vl) * smooth;
        const float f0 = s->fade; if (M != s->model || S != s->shape || V != s->kind || A != s->after) { s->fade -= k / (SR * .003f); if (s->fade <= 0) { s->fade = 0; s->model = M; s->shape = S; s->kind = V; s->after = A; s->at = -99; s->was[2] = 0; for (int c = 0; c < 2; c++) memset(s->c[c].z, 0, sizeof s->c[c].z), memset(s->c[c].cap, 0, sizeof s->c[c].cap), memset(s->c[c].px, 0, sizeof s->c[c].px), s->c[c].q = 0; } } else if (s->fade < 1) { s->fade += k / (SR * .003f); if (s->fade > 1) s->fade = 1; }
        const int m = s->model, sh = s->shape; const float to = log2f(base(m)) + span(m) * P->cut + P->track * log2f(s->hz / 220) + 5 * P->env * s->env + 5 * P->follow * s->fol; if (s->at < -50) s->at = to; s->at += (to - s->at) * smooth;
        const float fc = clampf(powf(2, s->at), m == PL_LOWER ? 1 : 20, 18000), g = tanf(3.14159265f * fc / (2 * SR)), R = s->rs, D = s->dr, dg = s->kind == PV_SOFT ? 1 + 9 * D * D : 1.5f + 40 * D * D * D, dn = s->kind == PV_SOFT ? 1 / (1 + 1.6f * D) : 1 / (1.2f + 1.4f * D);
        float in = LOUD, out = 1 / LOUD, a = 0, b = 0; Di di = {0};
        switch (m) {
        case PL_CEM: a = 4.15f * R * (2 - R) * (.6f + .4f * R) * (fc > 9000 ? clampf(1 - (fc - 9000) / 9000, .2f, 1) : 1); out /= 1 + kind[cem[sh]].comp * a; break;
        case PL_MOOG: a = 4.7f * R * (1.6f - .6f * R); out *= 1 + .2f * a; break;
        case PL_SEM: a = 1.8f * powf(.09f, R); b = .25f; if (sh == PS_BAND) out *= .5f + .5f * a; break;                                /* never sings by itself */
        case PL_SERGE: case PL_LOWER: a = 1.8f * powf(.0035f, R); b = .35f; in *= .35f + .65f * powf(a / 1.8f, .4f); break;           /* rings for long; what comes in is turned down with it */
        case PL_MFOS: a = 1.8f - 1.83f * R * (1.7f - .7f * R); b = .35f; in *= .6f + .4f * (1 - R); break;                       /* sings cleanly at the top, the lows as they were */
        case PL_STEINER: a = 2.15f * R * (1.5f - .5f * R); break;
        case PL_MS: a = 2.12f * R * (1.5f - .5f * R); break;
        case PL_DIODE: di_set(&di, g / 1.195f, 17.6f * R * R); out *= 1 + .22f * di.k; break; }
        /* gliding from sample to sample: what steps is what clicks */
        const float to4[8] = {g, a, in / LOUD, out, dg, dn * powf(10, s->vl / 20), 1 - expf(-6.2832f * 500 * powf(2, 6.3f * s->tn) / (2 * SR)), clampf(20 * D, 0, 1)}; float st[8], from[8]; if (s->was[2] <= 0) memcpy(s->was, to4, sizeof to4);
        for (int h = 0; h < 8; h++) from[h] = s->was[h], st[h] = (to4[h] - from[h]) / k, s->was[h] = to4[h];
        const int same = !memcmp(l + i, r + i, k * sizeof *l) && !memcmp(&s->c[0], &s->c[1], sizeof s->c[0]);      /* one sound on both sides, as from a mic: once */
        for (int c = 0; c < 2 - same; c++) { float *x = ch[c] + i, *z = s->c[c].z, *q = &s->c[c].q; for (int j = 0; j < k; j++) { const float g = from[0] + st[0] * j, G = g / (1 + g), a = from[1] + st[1] * j; float t[2]; twice(s->c[c].up, LOUD * x[j], t);
                const float f_in = from[2] + st[2] * j, f_out = from[3] + st[3] * j, d1 = from[4] + st[4] * j, d2 = from[5] + st[5] * j, d3 = from[6] + st[6] * j, wet = from[7] + st[7] * j;
                for (int h = 0; h < 2; h++) { float y = t[h]; if (wet > 0 && !s->after) y = drive(s->c[c].px, s->c[c].cap, s->kind, wet, d1, d2, d3, y); y *= f_in;
                    switch (m) { case PL_CEM: y = poles(z, q, kind[cem[sh]].tap, G, a, y); break; case PL_MOOG: y = moog(z, G, a, sh == PS_LOW2, y); break; case PL_STEINER: y = steiner(z, g, a, sh, y); break; case PL_MS: y = ms(z, G, a, sh == PS_HIGH2, y); break; case PL_DIODE: y = diode(z, &di, y); break; default: y = svf(z, g, a, b, sh, y); }
                    y *= f_out; if (wet > 0 && s->after) y = drive(s->c[c].px, s->c[c].cap, s->kind, wet, d1, d2, d3, LOUD * y) / LOUD; t[h] = y; }
                x[j] = half(s->c[c].down, t) * (f0 + (s->fade - f0) * j / k); }
            int bad = !(*q >= 0 && *q < 1e6f); for (int p = 0; p < 4; p++) bad |= !(z[p] > -50 && z[p] < 50); if (bad) { memset(z, 0, 4 * sizeof *z); *q = 0; memset(s->c[c].up, 0, sizeof s->c[c].up); memset(s->c[c].down, 0, sizeof s->c[c].down); memset(s->c[c].px, 0, sizeof s->c[c].px); memset(s->c[c].cap, 0, sizeof s->c[c].cap); } }
        if (same) memcpy(r + i, l + i, k * sizeof *l), s->c[1] = s->c[0];
    }
}
