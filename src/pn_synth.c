/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The complex oscillator, folder, four-pole filter (after the CEM3372) and its kinds are from SP-1 Quartet's west.c (MIT), by the same author. */
#include "pn_synth.h"
#include <math.h>
#include <string.h>
#define SR 48000.f
#define TAU 6.2831853f
const char *const py_waves[PY_WAVES] = {"made from the sound", "the sound itself", "saw", "square", "moving pulse", "wide saws", "FM", "FM by the sound", "ring by the sound", "noise", "west coast"};
const char *const py_filters[PF_KINDS] = {"low", "soft low", "band", "wide band", "soft high", "high", "notch", "phase", "your mouth"}, *const py_dirts[PD_KINDS] = {"warm", "fold", "crush"};
static float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static float blep(float p, float d) { if (p < d) { p /= d; return p + p - p * p - 1; } if (p > 1 - d) { p = (p - 1) / d; return p * p + p + p + 1; } return 0; }
static float saw(float p, float d) { return 2 * p - 1 - blep(p, d); }
static float step(float *p, float d) { *p += d; if (*p >= 1) *p -= 1; return *p; }
/* one turn of each waveform, from as many harmonics as fit under its pitch */
#define NBAND 4
static float wsin[1025], wtab[3][NBAND][1025];
static void tables(void)
{
    static const int harm[NBAND] = {120, 48, 18, 9}; if (wsin[256] > .5f) return;
    for (int i = 0; i <= 1024; i++) wsin[i] = sinf(TAU * (i & 1023) / 1024);
    for (int w = 0; w < 3; w++) for (int b = 0; b < NBAND; b++) { float *t = wtab[w][b], top = 0;
        for (int k = 1; k <= harm[b]; k++) { if (w < 2 && !(k & 1)) continue; float x = 3.14159265f * k / (harm[b] + 1), a = w == 0 ? (k & 2 ? -1.f : 1.f) / (k * k) : 1.f / k; if (w) a *= sinf(x) / x; for (int i = 0; i <= 1024; i++) t[i] += a * wsin[(i * k) & 1023]; }
        for (int i = 0; i <= 1024; i++) if (fabsf(t[i]) > top) top = fabsf(t[i]); for (int i = 0; i <= 1024; i++) t[i] /= top; }
}
static inline float look(const float *t, float p) { p -= floorf(p); p *= 1024; int i = (int)p; if (i > 1023) i = 1023; return t[i] + (t[i + 1] - t[i]) * (p - i); }
typedef struct { const float *a, *b; float ga, gb, mix, idx, fb, ratio; } West;        /* for a stretch of a few samples */
static West west(const Py *s, const PyParams *P, float hz)
{
    static const float gain[5] = {.75f, .86f, .47f, .71f, 1}; int b = hz < 165 ? 0 : hz < 415 ? 1 : hz < 1100 ? 2 : 3; float at = clampf(P->morph, 0, 1) * 4; int k = at >= 4 ? 3 : (int)at; const float *t[5] = {wsin, wtab[0][b], wtab[1][b], wtab[2][b], s->tab[s->now]};
    return (West){t[k], t[k + 1], gain[k], gain[k + 1], at - k, P->fm * P->fm * 3 / TAU, P->feedback * P->feedback * .55f / TAU, P->ratio > 0 ? P->ratio : 1};
}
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
/* one sample of a waveform; d: how much of a period it moves on, w: where the pulse turns */
static inline float osc(Py *s, int wave, float *ph, float d, float w, float sh, float x, int j, const West *W, float *st)
{
    static const float det[5] = {0, 1, -1, .52f, -.56f}; float y = 0;
    switch (wave) {
    case PY_SOURCE: { float p = step(ph, d) * 1024, w = s->fade > j ? 1 - (s->fade - j) / 512.f : 1; int q = (int)p; if (q > 1023) q = 1023; p -= q; const float *n1 = s->tab[s->now] + q, *n0 = s->tab[s->now ^ 1] + q; float A = n0[0] + (n0[1] - n0[0]) * p, B = n1[0] + (n1[1] - n1[0]) * p; y = A + (B - A) * w; if (sh > 0) y = .6f * sinf((1.5f + 9 * sh) * y) * sh + y * (1 - sh); break; }
    case PY_THRU: y = 2.2f * x * (1 + 5 * sh); if (sh > 0) y += (sinf(y * (1 + 2 * sh)) / (1 + 1.2f * sh) - y) * (sh < .1f ? sh * 10 : 1); break;                  /* and folded: new harmonics, at once */
    case PY_SAW: y = .6f * saw(step(ph, d), d); if (sh > 0) y = .7f * y + .42f * saw(step(ph + 1, d * (1 + .012f * sh)), d); break;
    case PY_SQUARE: case PY_PULSE: { float p = step(ph, d), q = p + w; if (q >= 1) q -= 1; y = .45f * (saw(p, d) - saw(q, d)); break; }
    case PY_WIDE: for (int u = 0; u < 5; u++) { float du = d * (1 + .02f * sh * det[u]); y += .3f * saw(step(ph + u, du), du); } break;
    case PY_FM: { float m = sinf(TAU * step(ph + 1, d * 2.003f)); y = 1.3f * sinf(TAU * step(ph, d) + (.3f + 7 * sh * (.25f + s->br)) * clampf(.25f / (d * 4 + .02f) / 3, .2f, 1) * m); break; }
    case PY_SOUNDFM: y = .8f * sinf(TAU * step(ph, d) + 40 * sh * x); break;
    case PY_RING: y = 2.5f * x * sinf(TAU * step(ph, d * (1 + 1.5f * sh))); break;
    case PY_WEST: { float m = look(wsin, st[0] + W->fb * (st[1] + st[2])), p = step(ph, d) + W->idx * m, a = look(W->a, p) * W->ga; st[2] = st[1]; st[1] = m; st[0] += d * W->ratio; if (st[0] >= 1) st[0] -= (int)st[0]; y = W->mix > 0 ? a + (look(W->b, p) * W->gb - a) * W->mix : a; break; }
    default: s->rng = s->rng * 1664525u + 1013904223u; y = 1.2f * (int)s->rng / 2147483648.f; }
    return y;
}
float py_slide(float x) { return .02f * powf(100, x); }
float py_rise(float x) { return x <= 0 ? 0 : .001f * powf(2000, x); }
float py_fall(float x) { return .01f * powf(300, x); }
static float pulse(int wave, float sh, float lfo) { return wave == PY_PULSE ? .5f + .42f * sh * sinf(TAU * lfo) : wave == PY_SQUARE ? .5f - .42f * sh : .5f; }
void py_init(Py *s) { memset(s, 0, sizeof *s); s->tap[4] = 1; tables(); s->rng = 31; for (int v = 0; v < PY_VOICES; v++) for (int i = 0; i < 5; i++) s->v[v].ph2[i] = .11f * i + .4f, s->v[v].ph[i] = .17f * i + .07f * v; for (int i = 0; i < PY_VOICES; i++) s->of[i] = -1; }
void py_wave(PyWave *s, const Pn *in, float hz, float top, float *t, int keep)
{
    float a[PY_HARM], sum = 1e-9f; memset(t, 0, 1025 * sizeof *t);
    if (in && !keep && pn_heard(in)->level > 0) { pn_harmonics(in, hz > 0 ? hz : 110, a, PY_HARM); for (int k = 0; k < PY_HARM; k++) s->harm[k] += (a[k] - s->harm[k]) * .35f; }      /* no note in it (rain, a crowd): a slice of its spectrum. In silence, the last */
    for (int k = 0; k < PY_HARM; k++) { a[k] = (k + 1) * top < 20000 ? s->harm[k] : 0; sum += a[k] * a[k]; }
    float re, im, g = .55f / sqrtf(sum);
    for (int k = 0; k < PY_HARM; k++) if (a[k] * g > .002f) { re = cosf(TAU * (k + 1) / 1024); im = sinf(TAU * (k + 1) / 1024); float ph = -3.14159265f * k * k / PY_HARM, c = cosf(ph) * a[k] * g, d = sinf(ph) * a[k] * g; for (int i = 0; i < 1024; i++) { t[i] += d; float x = c * re - d * im; d = c * im + d * re; c = x; } }      /* phases that keep it from peaking */
    t[1024] = t[0];
}
void py_newtable(Py *s, const float *t) { s->now ^= 1; memcpy(s->tab[s->now], t, sizeof s->tab[0]); s->fade = 512; }
/* folding and driving make harmonics far past what 48 kHz can hold, which come back as wrong notes. So: twice the rate, and between two samples the
 * mean of the curve, not its value (antiderivatives); then what is over 24 kHz is taken out. The halving and doubling: two rows of all-passes */
static const float hb[4] = {.109106f, .361633f, .633477f, .877443f};
static inline float allp(float *z, float a, float x) { float y = a * (x - z[1]) + z[0]; z[0] = x; z[1] = y; return y; }
static inline void twice(float *z, float x, float *o) { o[0] = allp(z + 4, hb[2], allp(z, hb[0], x)); o[1] = allp(z + 6, hb[3], allp(z + 2, hb[1], x)); }
static inline float half(float *z, const float *x) { float a = allp(z + 4, hb[2], allp(z, hb[0], x[1])), b = allp(z + 6, hb[3], allp(z + 2, hb[1], x[0])); return .5f * (a + b); }
static inline float lncosh(float x) { x = fabsf(x); return x + log1pf(expf(-2 * x)) - .69314718f; }
static inline float mean_sin(float *s, float x) { float d = x - s[0], c = cosf(x), y = fabsf(d) > .02f ? (s[1] - c) / d : sinf(.5f * (x + s[0])); s[0] = x; s[1] = c; return y; }
static inline float mean_tanh(float *s, float x) { float d = x - s[0], c = lncosh(x), y = fabsf(d) > .02f ? (c - s[1]) / d : tanhf(.5f * (x + s[0])); s[0] = x; s[1] = c; return y; }
static int start(Py *s, int slot, float hz, int voices)
{
    int b = -1; for (int i = 0; i < voices; i++) { int v = (s->next + i) % voices; if (s->v[v].slot < 0 && (b < 0 || s->v[v].a < s->v[b].a)) b = v; } if (b < 0) b = s->next % voices;       /* a silent one, or the quietest that is ringing out */
    if (s->v[b].slot >= 0) s->of[s->v[b].slot] = -1;
    s->next = b + 1; s->of[slot] = b; s->v[b].slot = slot; s->v[b].to = hz; if (s->v[b].a < 1e-3f) memset(s->v[b].z, 0, sizeof s->v[b].z); s->v[b].f = hz; s->v[b].of = hz; s->v[b].stage = 1; s->v[b].quick = 1; if (s->v[b].a < 1e-3f) s->v[b].fe = 0; return b;
}
/* fewer steps and fewer samples: each voice keeps its last one */
static float crush(Py *s, int v, float y, float amt) { if (--s->every[v] <= 0) { s->every[v] = 1 + (int)(amt * amt * 23); float q = powf(2, 9 - 7 * amt); s->kept[v] = rintf(y * q) / q; } return s->kept[v]; }
void py_process(Py *s, const PyParams *P, const float *hz, const float *vol, int notes, float rms, float bright, const float *in, float *out, float *raw, int n)
{
    memset(out, 0, n * sizeof *out); memset(raw, 0, n * sizeof *raw); int voices = P->voices < 1 ? 1 : P->voices > PY_VOICES ? PY_VOICES : P->voices;
    const int keep = P->glide > 0 || P->legato; s->since = P->hit ? 0 : s->since < 1 << 20 ? s->since + n : s->since;
    float up = 1 - expf(-1 / (SR * .003f * powf(330, P->attack))), dn = 1 - expf(-1 / (SR * .01f * powf(500, P->release))), oct = powf(2, P->octave), db = clampf((20 * log10f(rms + 1e-6f) + 50) / 44, 0, 1), sh = P->shape, up2 = powf(2, P->step2 / 12), amp[PY_VOICES] = {0};
    int own = P->wave == PY_THRU; static const float one = 220, full = 1; if (own) hz = &one, vol = &full, notes = 1;       /* no note needed, so nothing to wait for */
    for (int i = 0; i < PY_VOICES; i++) {
        float f = i < notes ? hz[i] : 0; int v = s->of[i]; if (v >= voices) s->v[v].slot = -1, s->of[i] = v = -1;
        if (f < 20) { if (v >= 0) s->v[v].slot = -1, s->of[i] = -1; continue; }
        if (v < 0) { if (keep && s->v[i % voices].slot < 0 && s->v[i % voices].a > .001f) { v = i % voices; s->v[v].slot = i; s->of[i] = v; s->v[v].stage = 1; s->v[v].of = f; s->v[v].quick = P->glide <= 0 || P->onlyslur; } else v = start(s, i, f, voices); }
        else if (!keep && fabsf(log2f(f / s->v[v].to)) > .05f) { s->v[v].slot = -1; s->of[i] = -1; v = start(s, i, f, voices); }
        else if (keep && fabsf(log2f(f / s->v[v].of)) > .06f) { int tongued = s->since < SR * .08f; s->v[v].of = f; s->v[v].quick = P->glide <= 0 || (P->onlyslur && tongued); if (!P->legato) s->v[v].stage = 1; }
        if (P->hit >> i & 1) { s->v[v].stage = 1; if (P->onlyslur) s->v[v].quick = 1; }      /* the same note again, or one that is on its way */
        s->v[v].to = f; amp[v] = vol[i] * rms * 2.7f; }
    const int K = P->filter < 0 || P->filter > PF_MOUTH ? 0 : P->filter; if (K < PF_MOUTH) { float q = 1 - expf(-n / (SR * .012f)); for (int i = 0; i < 5; i++) s->tap[i] += (kind[K].tap[i] - s->tap[i]) * q; s->comp += (kind[K].comp - s->comp) * q; }
    float res = 4.4f * P->res * (2 - P->res) * (.6f + .4f * P->res), fall = expf(-16 / (SR * py_fall(P->decay))), let = expf(-16 / (SR * py_fall(P->release2))), rise = P->attack2 > 0 ? 16 / (SR * py_rise(P->attack2)) : 1, wet = clampf(P->fold * 10, 0, 1), fk = 1 + 6.5f * P->fold, fs = P->symmetry * 1.5707963f; const int driven = P->drive > 0 && P->dirt != PD_CRUSH, bent = driven || wet > 0;
    { int was = s->loud; s->loud = db > (was ? .08f : .16f); if (own && s->loud && !was) for (int v = 0; v < PY_VOICES; v++) s->v[v].stage = 1; }        /* the sound itself has no notes: its envelope starts as it gets loud */
    for (int v = 0; v < PY_VOICES; v++) {
        float ta = s->v[v].slot >= 0 ? amp[v] : 0, slide = P->glide > 0 && !s->v[v].quick ? 1 - expf(-16 * 3 / (SR * py_slide(P->glide))) : .3f; if (s->v[v].a < 1e-5f && ta <= 0) { s->v[v].a = 0; continue; }
        for (int i = 0; i < n; i += 16) {
            int e = i + 16 < n ? i + 16 : n; if (!v) s->lev += (db - s->lev) * .05f, s->br += (bright - s->br) * .05f, s->fo += (P->follow - s->fo) * .25f; s->v[v].f *= powf(s->v[v].to / s->v[v].f, slide);
            float f = clampf(s->v[v].f * oct, 16, 9000), d = f / SR; step(&s->v[v].lfo, 16 * .31f / SR);
            float c = clampf((20 * log10f(s->v[v].a + 1e-6f) + 46) / 40, 0, 1); { float *q = &s->v[v].fe; if (s->v[v].slot < 0 || (own && !s->loud)) *q *= let; else if (s->v[v].stage) { *q += rise; if (*q >= 1) *q = 1, s->v[v].stage = 0; } else *q = P->sustain + (*q - P->sustain) * fall; } const West W = west(s, P, f * (P->mix2 > 0 && P->wave2 == PY_WEST && up2 > 1 ? up2 : 1));
            float fc = clampf(40 * powf(2, 8.8f * P->cutoff + 5 * P->loud * (s->lev - .4f) + 6 * P->bright * (s->br - .3f) + 5 * P->env * s->v[v].fe + 7 * P->open * s->fo - 5 * P->gate * (1 - c)) * (own ? 1 : sqrtf(f / 220)), 20, 18000), g = tanf(3.14159265f * fc / SR), G = g / (1 + g), rs = res * (fc > 9000 ? clampf(1 - (fc - 9000) / 9000, .2f, 1) : 1), ga = 1 / (1 + s->comp * rs), g2 = g, k = 1, k2 = 1, a1 = 1, a2 = 1;
            float *ph = s->v[v].ph, *z = s->v[v].z, w = pulse(P->wave, sh, s->v[v].lfo), w2 = pulse(P->wave2, sh, s->v[v].lfo), d2 = clampf(d * up2, 1e-4f, .2f), dg = 1 + 9 * P->drive * P->drive, dn_ = 1 / (1 + 1.6f * P->drive);
            if (P->filter == PF_MOUTH) { g = tanf(3.14159265f * clampf(P->mouth[0], 150, 1500) / SR); g2 = tanf(3.14159265f * clampf(P->mouth[1], 500, 4000) / SR); k = .5f - .42f * P->res; k2 = .4f - .32f * P->res; a1 = 1 / (1 + g * (g + k)); a2 = 1 / (1 + g2 * (g2 + k2)); }
            for (int j = i; j < e; j++) {
                float x = in[j], a = s->v[v].a += (ta - s->v[v].a) * (ta > s->v[v].a ? up : dn);
                float y = osc(s, P->wave, ph, d, w, sh, x, j, &W, &s->v[v].w[0].pm); if (P->mix2 > 0) y += (osc(s, P->wave2, s->v[v].ph2, d2, w2, sh, x, j, &W, &s->v[v].w[1].pm) - y) * P->mix2;
                if (P->drive > 0 && P->dirt == PD_CRUSH) y = crush(s, v, y, P->drive) * dn_;
                if (bent) { float t[2]; twice(s->v[v].up, y, t);
                    for (int h = 0; h < 2; h++) { float q = t[h]; if (driven) q = dn_ * (P->dirt == PD_FOLD ? .7f * mean_sin(&s->v[v].px[0], 1.6f * dg * q) : mean_tanh(&s->v[v].px[0], dg * q)); if (wet > 0) q += wet * (.75f * mean_sin(&s->v[v].x0[0], fk * 1.35f * q + fs) - q); t[h] = q; }
                    y = half(s->v[v].down, t); }
                raw[j] += P->wave == PY_RING || own ? y : y * (a > .002f ? 1 : a * 500);
                float o; if (K < PF_MOUTH) o = ga * poles(z, &s->v[v].q, s->tap, G, rs, y);
                else { float v3 = y - z[1], b1 = a1 * z[0] + a1 * g * v3, b2 = z[1] + g * b1; z[0] = tanhf(2 * b1 - z[0]); z[1] = 2 * b2 - z[1]; v3 = y - z[3]; float c1 = a2 * z[2] + a2 * g2 * v3, c2 = z[3] + g2 * c1; z[2] = 2 * c1 - z[2]; z[3] = 2 * c2 - z[3]; o = 2.2f * (k * b1 + .7f * k2 * c1) + .12f * y; }      /* the mouth: two resonances side by side */
                out[j] += o * (own ? .5f : P->wave == PY_RING ? clampf(a * 30, 0, 1) : a);
            }
            for (int q = 0; q < 4; q++) if (!(z[q] > -20 && z[q] < 20)) z[q] = 0;
        }
    }
    s->fade = s->fade > n ? s->fade - n : 0;
}
