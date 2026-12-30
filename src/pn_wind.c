/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The reed and jet models follow the published waveguide designs (Smith, Cook, Verge), written from the equations. */
#include "pn_wind.h"
#include <math.h>
#include <string.h>
#define SR 48000.f
#define TAU 6.28318531f
const char *pw_name(int m) { static const char *const n[PW_MODELS] = {"CLARINET", "SAX", "FLUTE", "FREE REED"}; return m < PW_MODELS ? n[m] : m == PW_SYNTH ? "polyphonic synth" : m == PW_SOLO ? "mono synth" : px_kind[m - PW_MODELS].name; }
/* how far each model is out of tune by itself, in cents, every 4 semitones from note 36: made by tools/tune.py */
static const float cal[PW_MODELS][16] = {
#include "pn_wind_cal.inc"
};
#ifdef PW_TUNE
float pw_cal_off = 0;
#endif
static float cents(int m, float n) { float x = (n - 36) / 4; x = x < 0 ? 0 : x > 14.999f ? 14.999f : x; int i = (int)x; return cal[m][i] + (cal[m][i + 1] - cal[m][i]) * (x - i); }
static float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static float rnd(PwSynth *s) { s->rng = s->rng * 1664525u + 1013904223u; return (float)(int32_t)s->rng / 2147483648.f; }
/* the synth's "made from the sound", with no sound to make it from: a soft reed's harmonics */
static void even_table(Py *y) { float t[1025]; py_init(y); for (int i = 0; i <= 1024; i++) { t[i] = 0; for (int h = 1; h < 13; h++) t[i] += .42f / h * sinf(TAU * h * i / 1024 + h * h * .4f); } py_newtable(y, t); py_newtable(y, t); }
void pw_init(PwSynth *s) { memset(s, 0, sizeof *s); s->rng = 7; px_init(&s->px); pz_init(&s->z); even_table(&s->py); for (int i = 0; i < 16; i++) s->tone[i] = .5f; for (int i = 0; i < PW_VOICES; i++) s->v[i].hz = 220; }
void pw_defaults(PwParams *p) { PwParams d = {PW_REED, .5f, .25f, 0, .15f, .25f, 2, 0, 0, .8f}; *p = d; }
void pw_off(PwSynth *s)
{
    if (!s->used) { pz_quiet(&s->z); return; } s->used = 0;        /* a third of a megabyte: only when there is something in it */
    even_table(&s->py); px_init(&s->px); pz_quiet(&s->z); for (int i = 0; i < PW_VOICES; i++) s->v[i].on = 0, s->v[i].env = 0, memset(s->v[i].d1, 0, sizeof s->v[i].d1), memset(s->v[i].d2, 0, sizeof s->v[i].d2); memset(s->fdn, 0, sizeof s->fdn); memset(s->breath, 0, sizeof s->breath); memset(s->src, 0, sizeof s->src);
}
static int boss(const PwSynth *s, const PwParams *P, int c) { int g = pz_master(&s->z, P->mpe, c); return g == c ? -1 : g; }
static float bend_of(const PwSynth *s, const PwParams *P, int c) { int g = boss(s, P, c); return s->bend[c] * pz_range(&s->z, P->mpe, c, P->bend_range) + (g >= 0 ? s->bend[g] * pz_range(&s->z, P->mpe, g, P->bend_range) : 0); }
static int slurs(const PwSynth *s, const PwParams *P, int c) { return P->mono && pz_master(&s->z, P->mpe, c) < 0 && !(P->mpe == PZ_EACH && c); }
void pw_midi(PwSynth *s, const PwParams *P, const uint8_t *m, int n)
{
    int hi = m[0] & 0xf0, c = m[0] & 15; if (n < 2) return; if (!s->used) s->used = 1;
    if (hi == 0x90 && n > 2 && m[2]) {
        if (pz_note(&s->z, c, m[1], 1) > 0 && P->mpe == PZ_EACH) s->bend[0] = 0, s->tone[0] = .5f;       /* what channel 1 said as a hole was its own */
        s->vel[c] = m[2] / 127.f; s->key[c][m[1]] = 0; PwVoice *v = 0; int slur = slurs(s, P, c);         /* the same air column: only its length changes */
        if (slur && P->mpe == PZ_EACH) for (int i = 0; i < PW_VOICES; i++) { PwVoice *q = &s->v[i]; if (q->ch != c || (!q->on && q->env < .001f)) continue; if (!v || (q->on && !v->on)) { if (v) v->on = 0; v = q; } else q->on = 0; }     /* channel 1's own: others may be sounding */
        if (slur && P->mpe != PZ_EACH) v = &s->v[0];
        if (!v) { for (int i = 0; i < PW_VOICES; i++) if (s->v[i].on && s->v[i].note == m[1] && s->v[i].ch == c) v = &s->v[i];
            if (!v) for (int i = 0; i < PW_VOICES; i++) { PwVoice *q = &s->v[(s->next + i) % PW_VOICES]; if (!q->on && (!v || q->env < v->env)) v = q; }
            if (!v) v = &s->v[s->next];
            s->next = (int)(v - s->v + 1) % PW_VOICES; }
        if (v->env < .001f) { memset(v->d1, 0, sizeof v->d1); memset(v->d2, 0, sizeof v->d2); v->z1 = v->z2 = v->dcx = v->dcy = v->p = 0; v->hz = 440 * powf(2, (m[1] + P->tune[m[1] % 12] - 69) / 12.f); }
        if (P->model >= PW_MODELS && !v->on && !slur) v->hz = 440 * powf(2, (m[1] + P->tune[m[1] % 12] + bend_of(s, P, c) - 69) / 12.f);
        v->fresh = !v->on || !slur; if (P->model < PW_MODELS) s->struck += v->fresh; v->quick = P->glide <= 0 || (P->onlyslur && !v->on); v->on = 1; v->note = m[1]; v->ch = c;
    } else if (hi == 0x80 || hi == 0x90) { pz_note(&s->z, c, m[1], 0); for (int i = 0; i < PW_VOICES; i++) if (s->v[i].on && s->v[i].note == m[1] && s->v[i].ch == c) s->v[i].on = 0, s->v[i].off_bend = bend_of(s, P, c); }      /* its channel may be bent for another note before this one has died */
    else if (hi == 0xd0) { s->src[c] |= 1; s->breath[c] = m[1] / 127.f; }
    else if (hi == 0xa0 && n > 2) s->key[c][m[1]] = m[2] / 127.f;
    else if (hi == 0xe0 && n > 2) s->bend[c] = ((m[1] | m[2] << 7) - 8192) / 8192.f;
    else if (hi == 0xb0 && n > 2 && pz_cc(&s->z, c, m[1], m[2])) return;
    else if (hi == 0xb0 && n > 2 && pz_breath(P->mpe, m[1])) { s->src[c] |= 1; s->breath[c] = m[2] / 127.f; }     /* breath by any of its names; none seen yet: velocity blows */
    else if (hi == 0xb0 && n > 2) switch (m[1]) {
        case 1: s->mod = m[2] / 127.f; break; case 65: s->porta = m[2] >= 64; break; case 74: s->tone[c] = m[2] / 127.f; break;
        case 120: pw_off(s); break; case 123: pz_quiet(&s->z); for (int i = 0; i < PW_VOICES; i++) s->v[i].on = 0; break; }
}
static float rd(const float *d, int w, float len)      /* third order between samples: bright and in tune at any length */
{
    int i = (int)len; float f = len - i; const int M = PW_DELAY - 1;
    float a = d[(w - i + 1) & M], b = d[(w - i) & M], c = d[(w - i - 1) & M], e = d[(w - i - 2) & M];
    return a * (-f * (f - 1) * (f - 2) / 6) + b * ((f + 1) * (f - 1) * (f - 2) / 2) + c * (-(f + 1) * f * (f - 2) / 2) + e * ((f + 1) * f * (f - 1) / 6);
}
static float reed(float pd, float stiff) { return clampf(.7f + stiff * pd, -1, 1); }
void pw_process(PwSynth *s, const PwParams *P, float *L, float *R, int n)
{
    if (!s->used || P->space > 0) s->used = 1; int M = P->model < 0 || P->model >= PW_ALL ? 0 : P->model; const int S = M >= PW_SYNTH, X = M >= PW_MODELS; float vibd = clampf(P->vibrato + s->mod, 0, 1);
    for (int i = 0; i < n; i += 16) {
        int k = n - i < 16 ? n - i : 16; float mix[16] = {0}, xl[16] = {0}, xr[16] = {0}; PxNote pn[PW_VOICES] = {{0}}; s->heard[0] = 0; s->vib += 5.2f * k / SR; if (s->vib > 1) s->vib -= 1; float vb = sinf(TAU * s->vib);
        for (int q = 0; q < PW_VOICES; q++) {
            PwVoice *v = &s->v[q]; float given = P->hz && q < P->notes ? P->hz[q] : 0;
            if (P->hz) { int on = given > 20, new_ = on && (!v->on || fabsf(log2f(given / v->ext)) > .05f || (!i && P->hit >> q & 1)); if (new_) { if (!v->on && v->env < .001f) { memset(v->d1, 0, sizeof v->d1); memset(v->d2, 0, sizeof v->d2); v->z1 = v->z2 = v->dcx = v->dcy = v->p = 0; } if (!v->on) v->hz = given; v->fresh = 1; } v->on = on; v->ch = 0; if (on) v->ext = given; }
            if (!v->on && v->env < 1e-4f) { v->env = 0; if (X) pn[q].hz = v->hz; continue; }
            int c = v->ch, g = boss(s, P, c); float b = s->src[c] ? s->breath[c] : g >= 0 && s->src[g] ? s->breath[g] : s->vel[c]; if (s->key[c][v->note] > 0) b = s->key[c][v->note];
            if (P->hz) b = q < P->notes ? sqrtf(clampf(P->loud * P->vol[q] / .14f, 0, 1.2f)) : 0; if (!v->on) b = 0;
            b *= 1 + .10f * vibd * vb; float tone = clampf(P->bright + (s->tone[c] - .5f) + (g >= 0 ? s->tone[g] - .5f : 0), 0, 1); if (P->hz) tone = clampf(P->bright + .8f * (P->tilt - .4f), 0, 1);
            float note = v->note + P->tune[v->note % 12] + (v->on ? bend_of(s, P, c) : v->off_bend) + .10f * vibd * vb;
            if (P->hz) note = 69 + 12 * log2f(v->ext / 440) + .10f * vibd * vb;       /* the player's own bends are in it */
            if (b >= s->heard[0]) s->heard[0] = b, s->heard[1] = tone, s->heard[2] = v->hz;
            float hz = clampf(440 * powf(2, (note - 69 - (X ? 0 : cents(M, note) / 100)) / 12), 30, 4000); v->hz += (hz - v->hz) * (1 - expf(-k / (SR * (s->porta ? .06f : P->hz ? .002f : slurs(s, P, c) ? (v->quick ? .006f : P->glide / 3) : .002f))));
            if (X) { s->struck += v->fresh != 0; pn[q] = (PxNote){v->on, v->fresh, v->hz, clampf(b, 0, 1.2f), tone}; v->fresh = 0; continue; }
            float f = v->hz, z = .5f - .42f * tone, per = SR / f;     /* z: the bell's filter, one zero */
            for (int j = 0; j < k; j++) {
                v->env += (b - v->env) * (b > v->env ? .004f : .0018f); float e = v->env, ns = rnd(s) * P->air, y = 0;
                float gr = 1; if (P->growl > 0) { v->gph += f * .5f / SR; if (v->gph > 1) v->gph -= 1; gr = 1 + .5f * P->growl * sinf(TAU * v->gph) + .15f * P->growl * rnd(s); }
                if (M == PW_REED) {
                    float pm = (e > .015f ? .55f + .30f * e : e * 36.7f) * gr * (1 + .16f * ns), x = rd(v->d1, v->w, clampf(per * .5f - z - 1, 3, PW_DELAY - 4)), ft = -.95f * ((1 - z) * x + z * v->z1); v->z1 = x;
                    float pd = ft - pm, o = pm + pd * reed(pd, -.3f - .06f * tone); v->w = (v->w + 1) & (PW_DELAY - 1); v->d1[v->w] = o; y = o * .8f;
                } else if (M == PW_SAX) {
                    float len = clampf(per - z - 1, 8, PW_DELAY - 4), pm = (e > .015f ? .55f + .32f * e : e * 36) * gr * (1 + .12f * ns);
                    float x = rd(v->d1, v->w, len * .8f), t = -.95f * ((1 - z) * x + z * v->z1), a2 = rd(v->d2, v->w, len * .2f), o = t - a2, pd = pm - o; v->z1 = x;
                    v->w = (v->w + 1) & (PW_DELAY - 1); v->d2[v->w] = t; v->d1[v->w] = pm - pd * reed(pd, .3f) - t; y = o * .7f;
                } else if (M == PW_FLUTE) {
                    float pm = (e > .01f ? .95f + .25f * e : e * 95) * gr * (1 + (.08f + .22f * (1 - e)) * ns), pole = .72f - .28f * tone, len = clampf(per * 1.5f - .6f - pole / (1 - pole), 8, PW_DELAY - 4), x = rd(v->d1, v->w, len);
                     v->z1 = -(1 - pole) * x + pole * v->z1; float t = v->z1 - v->dcx + .995f * v->dcy; v->dcx = v->z1; v->dcy = t;
                    v->w = (v->w + 1) & (PW_DELAY - 1); v->d2[v->w] = pm - .5f * t; float jd = rd(v->d2, v->w, clampf(len * .32f, 3, PW_DELAY - 4)); jd = clampf(jd * (jd * jd - 1), -1, 1);
                    v->d1[v->w] = jd + .5f * t; y = x * .9f + .05f * ns * e;
                } else {
                    v->ph += f / SR; if (v->ph >= 1) v->ph -= 1; float u = sinf(TAU * v->ph) + .12f * tone * sinf(2 * TAU * v->ph + .7f), cut = .75f - 1.15f * (e < 1 ? e : 1) * (.45f + .55f * tone) * gr, w2 = .06f + 60 / SR * f / 220, h = u - cut;
                    h = .5f * (h + sqrtf(h * h + w2 * w2)); float fl = h * (1 + .06f * ns); y = (fl - v->p) * SR / f * .055f; v->p = fl; v->z2 += (y - v->z2) * (.25f + .7f * tone); y = v->z2;
                }
                float d = y - v->last; v->last = y; v->z2 = M == PW_FREE ? v->z2 : .996f * v->z2 + d; float o = M == PW_FREE ? y : v->z2;     /* the steady wind taken out */
                if (!(o > -8 && o < 8)) { memset(v->d1, 0, sizeof v->d1); memset(v->d2, 0, sizeof v->d2); v->z1 = v->z2 = v->dcx = v->dcy = v->p = v->last = o = 0; }
                mix[j] += o * sqrtf(e > 0 ? e : 0);
            }
        }
        if (S) {       /* the synth, played by the same breath. A voice of ours is free as soon as its note ends: the synth lets it ring */
            float hz[PW_VOICES], vol[PW_VOICES], top = 1e-4f, o[16], raw[16]; unsigned hit = 0; static const float none[16]; PyParams Y = P->synth; for (int q = 0; q < PW_VOICES; q++) { hz[q] = pn[q].on ? pn[q].hz : 0; if (pn[q].breath > top) top = pn[q].breath; if (pn[q].fresh) hit |= 1u << q; s->v[q].env = pn[q].on ? .01f : 0; }
            for (int q = 0; q < PW_VOICES; q++) vol[q] = pn[q].breath * pn[q].breath / (top * top); if (M == PW_SOLO) { int one = 0; for (int q = 0; q < PW_VOICES; q++) if (hz[q] > 0 && (vol[q] > vol[one] || hz[one] <= 0)) one = q; hz[0] = hz[one]; vol[0] = vol[one]; hit = hit >> one & 1; Y.voices = 1; }
            Y.legato = 1; Y.glide = 0; Y.hit = hit; Y.mouth[0] = 300 + 500 * s->heard[1]; Y.mouth[1] = 900 + 1400 * s->heard[1]; py_process(&s->py, &Y, hz, vol, M == PW_SOLO ? 1 : PW_VOICES, .3f * top * top, s->heard[1], P->in ? P->in + i : none, o, raw, k); for (int j = 0; j < k; j++) xl[j] = xr[j] = mix[j] = 2.2f * o[j]; }
        else if (X) { PxParams xp = {M - PW_MODELS, {clampf(P->own[0], 0, 1), P->own[1], P->own[2], P->own[3]}, P->tail, clampf(P->growl, 0, 1), P->air, P->rub}; px_process(&s->px, &xp, pn, xl, xr, k); for (int q = 0; q < PW_VOICES; q++) s->v[q].env = s->px.v[q].e; for (int j = 0; j < k; j++) mix[j] = .5f * (xl[j] + xr[j]); }
        static const int len[4] = {1553, 2111, 2789, 3547};
        s->wet = P->space > 0 ? 48000 * 2 : s->wet > 0 ? s->wet - k : 0; if (!s->wet) { if (s->used != 2) memset(s->fdn, 0, sizeof s->fdn), memset(s->fl, 0, sizeof s->fl), s->used = 2;       /* no space: nothing spent on it, once it has died away */
            for (int j = 0; j < k; j++) { float x = mix[j] * .42f * P->level, w = X ? .21f * P->level * (xl[j] - xr[j]) : 0; L[i + j] += tanhf(x + w); R[i + j] += tanhf(x - w); } continue; }
        for (int j = 0; j < k; j++) { float x = mix[j] * .42f * P->level, d[4], sum = 0; for (int q = 0; q < 4; q++) { d[q] = s->fdn[q][(s->fp - len[q]) & 4095]; s->fl[q] += (d[q] - s->fl[q]) * .45f; d[q] = s->fl[q]; sum += d[q]; }
            for (int q = 0; q < 4; q++) s->fdn[q][s->fp] = (d[q] - sum * .5f) * (.72f + .22f * P->space) + x * (q & 1 ? -.5f : .5f);
            s->fp = (s->fp + 1) & 4095; float w = X ? .21f * P->level * (xl[j] - xr[j]) : 0, l = x + w + P->space * .7f * (d[0] + d[2]), r = x - w + P->space * .7f * (d[1] + d[3]); L[i + j] += tanhf(l); R[i + j] += tanhf(r); }
    }
}
