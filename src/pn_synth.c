/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "pn_synth.h"
#include <math.h>
#include <string.h>
#define SR 48000.f
#define TAU 6.2831853f
const char *const py_waves[PY_WAVES] = {"made from the sound", "the sound itself", "saw", "square", "moving pulse", "wide saws", "FM", "FM by the sound", "ring by the sound", "noise"};
static float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static float blep(float p, float d) { if (p < d) { p /= d; return p + p - p * p - 1; } if (p > 1 - d) { p = (p - 1) / d; return p * p + p + p + 1; } return 0; }
static float saw(float p, float d) { return 2 * p - 1 - blep(p, d); }
static float step(float *p, float d) { *p += d; if (*p >= 1) *p -= 1; return *p; }
void py_init(Py *s) { memset(s, 0, sizeof *s); s->rng = 31; for (int v = 0; v < PY_VOICES; v++) for (int i = 0; i < 5; i++) s->v[v].ph[i] = .17f * i + .07f * v; for (int i = 0; i < PY_VOICES; i++) s->of[i] = -1; }
void py_wave(PyWave *s, const Pn *in, float hz, float top, float *t)
{
    float a[PY_HARM], sum = 1e-9f; memset(t, 0, 1025 * sizeof *t);
    if (in && pn_heard(in)->level > 0) { pn_harmonics(in, hz > 0 ? hz : 110, a, PY_HARM); for (int k = 0; k < PY_HARM; k++) s->harm[k] += (a[k] - s->harm[k]) * .35f; }      /* no note in it (rain, a crowd): a slice of its spectrum. In silence, the last */
    for (int k = 0; k < PY_HARM; k++) { a[k] = (k + 1) * top < 20000 ? s->harm[k] : 0; sum += a[k] * a[k]; }
    float re, im, g = .55f / sqrtf(sum);
    for (int k = 0; k < PY_HARM; k++) if (a[k] * g > .002f) { re = cosf(TAU * (k + 1) / 1024); im = sinf(TAU * (k + 1) / 1024); float ph = -3.14159265f * k * k / PY_HARM, c = cosf(ph) * a[k] * g, d = sinf(ph) * a[k] * g; for (int i = 0; i < 1024; i++) { t[i] += d; float x = c * re - d * im; d = c * im + d * re; c = x; } }      /* phases that keep it from peaking */
    t[1024] = t[0];
}
void py_newtable(Py *s, const float *t) { s->now ^= 1; memcpy(s->tab[s->now], t, sizeof s->tab[0]); s->fade = 512; }
static int start(Py *s, int slot, float hz, int voices)
{
    int b = -1; for (int i = 0; i < voices; i++) { int v = (s->next + i) % voices; if (s->v[v].slot < 0 && (b < 0 || s->v[v].a < s->v[b].a)) b = v; } if (b < 0) b = s->next % voices;       /* a silent one, or the quietest that is ringing out */
    if (s->v[b].slot >= 0) s->of[s->v[b].slot] = -1;
    s->next = b + 1; s->of[slot] = b; s->v[b].slot = slot; s->v[b].to = hz; if (s->v[b].a < 1e-3f) memset(s->v[b].z, 0, sizeof s->v[b].z); s->v[b].f = hz; return b;
}
void py_process(Py *s, const PyParams *P, const float *hz, const float *vol, int notes, float rms, float bright, const float *in, float *out, float *raw, int n)
{
    static const float det[5] = {0, 1, -1, .52f, -.56f}; memset(out, 0, n * sizeof *out); memset(raw, 0, n * sizeof *raw); int voices = P->voices < 1 ? 1 : P->voices > PY_VOICES ? PY_VOICES : P->voices;
    float up = 1 - expf(-1 / (SR * .003f * powf(330, P->attack))), dn = 1 - expf(-1 / (SR * .01f * powf(500, P->release))), oct = powf(2, P->octave), db = clampf((20 * log10f(rms + 1e-6f) + 50) / 44, 0, 1), sh = P->shape, amp[PY_VOICES] = {0};
    int own = P->wave == PY_THRU; static const float one = 220, full = 1; if (own) hz = &one, vol = &full, notes = 1;       /* no note needed, so nothing to wait for */
    for (int i = 0; i < PY_VOICES; i++) {
        float f = i < notes ? hz[i] : 0; int v = s->of[i]; if (v >= voices) s->v[v].slot = -1, s->of[i] = v = -1;
        if (f < 20) { if (v >= 0) s->v[v].slot = -1, s->of[i] = -1; continue; }
        if (v < 0) { if (P->glide > 0 && s->v[i % voices].slot < 0 && s->v[i % voices].a > .001f) { v = i % voices; s->v[v].slot = i; s->of[i] = v; } else v = start(s, i, f, voices); }
        else if (P->glide <= 0 && fabsf(log2f(f / s->v[v].to)) > .05f) { s->v[v].slot = -1; s->of[i] = -1; v = start(s, i, f, voices); }
        s->v[v].to = f; amp[v] = vol[i] * rms * 2.7f; }
    for (int v = 0; v < PY_VOICES; v++) {
        float ta = s->v[v].slot >= 0 ? amp[v] : 0, slide = P->glide > 0 ? 1 - expf(-16 / (SR * .01f * powf(35, P->glide))) : .3f; if (s->v[v].a < 1e-5f && ta <= 0) { s->v[v].a = 0; continue; }
        for (int i = 0; i < n; i += 16) {
            int e = i + 16 < n ? i + 16 : n; if (!v) s->lev += (db - s->lev) * .05f, s->br += (bright - s->br) * .05f; s->v[v].f *= powf(s->v[v].to / s->v[v].f, slide);
            float f = clampf(s->v[v].f * oct, 16, 9000), d = f / SR; step(&s->v[v].lfo, 16 * .31f / SR);
            float fc = clampf(40 * powf(2, 8.6f * P->cutoff + 5 * P->loud * (s->lev - .4f) + 6 * P->bright * (s->br - .3f)) * (own ? 1 : sqrtf(f / 220)), 30, 17000), g = tanf(3.14159265f * fc / SR), k = 1.9f - 1.82f * P->res, k2 = 1.41f, a1 = 1 / (1 + g * (g + k)), a2 = 1 / (1 + g * (g + k2));
            float *ph = s->v[v].ph, *z = s->v[v].z, w = .5f; if (P->wave == PY_PULSE) w = .5f + .42f * sh * sinf(TAU * s->v[v].lfo); if (P->wave == PY_SQUARE) w = .5f - .42f * sh;
            for (int j = i; j < e; j++) {
                float y = 0, x = in[j], a = s->v[v].a += (ta - s->v[v].a) * (ta > s->v[v].a ? up : dn);
                switch (P->wave) {
                case PY_SOURCE: { float p = step(ph, d) * 1024, w = s->fade > j ? 1 - (s->fade - j) / 512.f : 1; int q = (int)p; if (q > 1023) q = 1023; p -= q; const float *n1 = s->tab[s->now] + q, *n0 = s->tab[s->now ^ 1] + q; float A = n0[0] + (n0[1] - n0[0]) * p, B = n1[0] + (n1[1] - n1[0]) * p; y = A + (B - A) * w; if (sh > 0) y = .6f * sinf((1.5f + 9 * sh) * y) * sh + y * (1 - sh); break; }
                case PY_THRU: y = 2.2f * x * (1 + 5 * sh); if (sh > 0) y += (sinf(y * (1 + 2 * sh)) / (1 + 1.2f * sh) - y) * (sh < .1f ? sh * 10 : 1); break;                  /* and folded: new harmonics, at once */
                case PY_SAW: y = .6f * saw(step(ph, d), d); if (sh > 0) y = .7f * y + .42f * saw(step(ph + 1, d * (1 + .012f * sh)), d); break;
                case PY_SQUARE: case PY_PULSE: { float p = step(ph, d), q = p + w; if (q >= 1) q -= 1; y = .45f * (saw(p, d) - saw(q, d)); break; }
                case PY_WIDE: for (int u = 0; u < 5; u++) { float du = d * (1 + .02f * sh * det[u]); y += .3f * saw(step(ph + u, du), du); } break;
                case PY_FM: { float m = sinf(TAU * step(ph + 1, d * 2.003f)); y = 1.3f * sinf(TAU * step(ph, d) + (.3f + 7 * sh * (.25f + s->br)) * clampf(.25f / (d * 4 + .02f) / 3, .2f, 1) * m); break; }
                case PY_SOUNDFM: y = .8f * sinf(TAU * step(ph, d) + 40 * sh * x); break;
                case PY_RING: y = 2.5f * x * sinf(TAU * step(ph, d * (1 + 1.5f * sh))); break;
                default: s->rng = s->rng * 1664525u + 1013904223u; y = 1.2f * (int)s->rng / 2147483648.f; }
                raw[j] += P->wave == PY_RING || own ? y : y * (a > .002f ? 1 : a * 500);
                /* two filters in a row, the first one singing */
                float v3 = y - z[1], b1 = a1 * z[0] + a1 * g * v3, b2 = z[1] + g * b1; z[0] = tanhf(2 * b1 - z[0]); z[1] = 2 * b2 - z[1]; y = b2;
                v3 = y - z[3]; b1 = a2 * z[2] + a2 * g * v3; b2 = z[3] + g * b1; z[2] = 2 * b1 - z[2]; z[3] = 2 * b2 - z[3];
                out[j] += b2 * (own ? .5f : P->wave == PY_RING ? clampf(a * 30, 0, 1) : a);
            }
            for (int q = 0; q < 4; q++) if (!(z[q] > -20 && z[q] < 20)) z[q] = 0;
        }
    }
    s->fade = s->fade > n ? s->fade - n : 0;
}
