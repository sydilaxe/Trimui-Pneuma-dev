/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "pn_flex.h"
#include "pn_bank.h"
#include "pn_hiss.h"
#include "pn_track.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#define SR 48000
#define EDGE 240                       /* 5 ms at both ends, so that it goes round without a click */
#define LEAST 34                       /* looks (180 ms): a stretch for one player is no shorter */
#ifndef SURE
#define SURE .85f                      /* how much of the sound has to be this one note's, for it to be one */
#endif
#define WIDE 3                         /* looks: from one player to the other */
FlexTake *flex_new(const float *x, int n, int kind)
{
    FlexTake *t = calloc(1, sizeof *t); if (!t || n < 4 * EDGE) { free(t); return NULL; }
    t->n = n; t->kind = kind; t->near_ = n / VP_EAR + 1; t->x = malloc(n * sizeof(float)); t->ear = calloc(t->near_, sizeof *t->ear); if (!t->x || !t->ear) { flex_free(t); return NULL; }
    for (int i = 0; i < n; i++) { const int a = i, z = n - 1 - i, e = a < z ? a : z; t->x[i] = x[i] * (e < EDGE ? e / (float)EDGE : 1); } return t;
}
void flex_free(FlexTake *t) { if (!t) return; vp_free(atomic_load(&t->lite)); vp_free(atomic_load(&t->solo)); vp_free(atomic_load(&t->bands)); free(t->x); free(t->ear); free(t); }
/* what is heard, a look each 5.3 ms. What the ears say comes late; here it can be put where it belongs */
#define LAG 3                          /* looks a note is late, about */
static int hear(FlexTake *t)
{
    Pt *pt = calloc(1, sizeof *pt); Pb *pb = calloc(1, sizeof *pb); Ph *ph = calloc(1, sizeof *ph); const int m = t->near_; float *hz = calloc(m, sizeof *hz), *hiss = calloc(m, sizeof *hiss); uint8_t *two = calloc(m, 1); int ok = pt && pb && ph && hz && hiss && two;
    if (ok) { pt_start(pt); pb_init(pb); float gate = .002f; for (int i = 0; i < m && !atomic_load(&t->drop); i++) { float b[64]; for (int k = 0; k < 4; k++) { const int a = i * VP_EAR + 64 * k; for (int j = 0; j < 64; j++) b[j] = a + j < t->n ? t->x[a + j] : 0; ph_process(ph, b, 64, pt->hz, .5f, gate, NULL); pt_track(pt, b, 64, gate); pb_process(pb, b, 64, pt->rms, gate); }
            float better = 0; const float one = pt->hz > 0 ? pb_explains(pb, pt->hz, &better) : 0; hz[i] = pt->out; hiss[i] = ph->u; two[i] = ph->u > .5f || pt->rms < gate ? 2 : !(pt->out > 0 && one > SURE); }
        /* an s or silence goes with what is before it; with what comes after, at the start */
        { int i = 0; while (i < m && two[i] == 2) i++; const uint8_t a = i < m ? two[i] : 0; for (int k = 0; k < i; k++) two[k] = a; for (; i < m; i++) if (two[i] == 2) two[i] = two[i - 1]; }
        for (int i = 0; i < m; i++) { const int l = i + LAG < m ? i + LAG : m - 1; t->ear[i] = (VpEar){.hz = two[l] ? 0 : hz[l], .hiss = hiss[l] > .5f, .solo = two[l] ? 0 : 255}; }
        /* no player for less than LEAST: a short stretch of single notes goes to the bands, which can do both; then a short one of many that is left is a slip */
        for (int pass = 0; pass < 2; pass++) for (int i = 0; i < m;) { int j = i; while (j < m && t->ear[j].solo == t->ear[i].solo) j++; if (j - i < (pass ? LEAST / 3 : LEAST) && (t->ear[i].solo != 0) == !pass && !(i == 0 && j == m)) for (int k = i; k < j; k++) t->ear[k].solo = pass ? 255 : 0; i = j; }
        int s = 0; for (int i = 0; i < m; i++) s += t->ear[i].solo == 255; t->one = s / (float)m;
        for (int i = 0; i < m; i++) two[i] = t->ear[i].solo == 255;       /* and from one to the other by and by */
        for (int i = 0; i < m; i++) { int s1 = 0, c = 0; for (int k = -WIDE; k <= WIDE; k++) if (i + k >= 0 && i + k < m) s1 += two[i + k], c++; t->ear[i].solo = 255 * s1 / c; } }
    free(pt); free(pb); free(ph); free(hz); free(hiss); free(two); return ok && !atomic_load(&t->drop);
}
void flex_make(FlexTake *t)
{
    const int grainy = t->kind == FX_GRAINY; VpEncode e = {.type = VP_LITE, .attacks = -1}; atomic_store(&t->lite, vp_encode(t->x, t->n, 1, SR, &e)); atomic_store(&t->stage, 1); if (atomic_load(&t->drop)) return;
    if (!grainy) { if (!hear(t)) return; e = (VpEncode){.type = VP_SOLO, .attacks = -1, .ear = t->ear, .near_ = t->near_}; if (t->one > 0 || t->alone) atomic_store(&t->solo, vp_encode(t->x, t->n, 1, SR, &e)); atomic_store(&t->stage, 2); if (atomic_load(&t->drop)) return; }
    e = (VpEncode){.type = VP_PHRASE, .attacks = -1, .grainy = grainy, .per_octave = 4, .threads = 2}; if (!grainy) e.ear = t->ear, e.near_ = t->near_;
    atomic_store(&t->bands, vp_encode(t->x, t->n, 1, SR, &e)); atomic_store(&t->stage, 3);
}
int flex_plain(const FlexSet *p) { return fabsf(p->time - 1) < 1e-3f && fabsf(p->pitch) < 1e-3f && fabsf(p->formant) < 1e-3f && p->beats <= 0 && p->kind == FX_FINE; }
static float rnd(Flex *s) { s->rng = s->rng * 1103515245u + 12345u; return (s->rng >> 16 & 0x7fff) / 16384.f - 1; }
static void begin(Flex *s, VpVoice *v, const VpSample *of, double at) { (void)s; vp_start(v, of, SR, at); v->set.loop = 1; v->set.follow = 0; }
static void block(Flex *s, const FlexSet *p, float *out)        /* 64 of them */
{
    FlexTake *t = s->take; const double len = t->n; double speed = p->time;
    if (p->beats > 0 && p->bpm > 0) { speed *= len / SR / (p->beats * 60 / p->bpm);
        if (p->follows && fabsf(p->time - 1) < 1e-3f) { if (s->from_beat < -1e8) s->from_beat = rint(p->beat - s->at / len * p->beats); double e = fmod((p->beat - s->from_beat) / p->beats - s->at / len, 1); e -= rint(e); e *= len / SR; speed *= 1 + (e > .1 ? .05 : e < -.1 ? -.05 : e * .5); } else s->from_beat = -1e9; }        /* e: seconds behind the clock; made up for, and not heard */
    else s->from_beat = -1e9;
    /* standing still, or nearly, one moment would repeat as a buzz: it is looked at from a little to either side */
    const double slow = fabs(speed) < .2 ? 1 - fabs(speed) / .2 : 0; if (--s->drift_n <= 0) s->drift_n = 20 + (int)(20 * (1 + rnd(s))), s->drift_to = rnd(s); const float was = s->drift; s->drift += (s->drift_to - s->drift) * .04f; const double go = speed + slow * (s->drift - was) * .035 * SR / 64;
    const VpSample *lite = atomic_load(&t->lite), *bands = atomic_load(&t->bands), *solo = atomic_load(&t->solo), *best = bands ? bands : lite; VpVoice *v = &s->v[s->at_v];
    if (s->of[s->at_v] != best && s->fade <= 0) { const double at = s->of[s->at_v] ? v->at : s->at; s->at_v ^= 1; v = &s->v[s->at_v]; begin(s, v, best, at); s->fade = s->of[s->at_v ^ 1] ? 1 : 0; s->of[s->at_v] = best; }
    const int i = (int)(s->at / VP_EAR); float want = solo ? t->ear[i < t->near_ ? i : t->near_ - 1].solo / 255.f : 0;
    { const float far_ = fabsf(p->pitch) > fabsf(p->formant) ? fabsf(p->pitch) : fabsf(p->formant); if (bands || !t->alone) want *= far_ < 1 ? far_ : 1; }       /* as long as only time is another, the bands are truer for one note too */
    float b[2][64] = {{0}}, c[64] = {0}; const int need = want < 1 || s->mix < 1 || s->fade > 0;
    if (want > 0 && !s->singing) begin(s, &s->solo, solo, s->at), s->singing = 1;
    if (need && s->lost) vp_seek(v, s->at); s->lost = !need;
    VpVoice *all[3] = {v, &s->v[s->at_v ^ 1], &s->solo}; for (int k = 0; k < 3; k++) { all[k]->set.time = (float)go; all[k]->set.pitch = p->pitch; all[k]->set.formant = p->formant; }
    if (need) vp_render(v, b[0], NULL, 64); if (s->fade > 0) vp_render(all[1], b[1], NULL, 64); if (s->singing) vp_render(&s->solo, c, NULL, 64);
    const float f0 = s->fade, f1 = f0 > .1f ? f0 - .1f : 0, m0 = s->mix, m1 = want;
    for (int q = 0; q < 64; q++) { const float u = (q + 1) / 64.f, f = f0 + (f1 - f0) * u, m = m0 + (m1 - m0) * u, x = f > 0 ? sqrtf(1 - f) * b[0][q] + sqrtf(f) * b[1][q] : b[0][q]; out[q] = m <= 0 ? x : m >= 1 ? c[q] : sqrtf(1 - m) * x + sqrtf(m) * c[q]; }
    s->fade = f1; if (!f1) s->of[s->at_v ^ 1] = NULL; s->mix = m1; if (m1 <= 0) s->singing = 0;
    s->at = need ? v->at : s->solo.at; if (need && s->singing && fabs(s->solo.at - v->at) > 480 && fabs(s->solo.at - v->at) < len - 480) vp_seek(&s->solo, v->at);
}
void flex_run(Flex *s, const FlexSet *p, float *x, int n, int playing, int *head)
{
    FlexTake *in = atomic_load(&s->next);
    if (in && !atomic_load(&s->gone)) { in = atomic_exchange(&s->next, NULL); if (in) { atomic_store(&s->gone, s->take); s->take = in; s->of[0] = s->of[1] = NULL; s->singing = s->lost = 0; s->fade = s->mix = 0; if (s->at >= in->n) s->at = 0; } }
    const int want = playing && s->take && s->take->no == p->no && atomic_load(&s->take->stage) > 0 && atomic_load(&s->take->lite) && !flex_plain(p); if (!playing || !s->take || s->take->no != p->no) { s->wet = 0; s->on = 0; return; }
    if (!want && !s->on) return;
    if (!s->on) { s->at = *head - n; if (s->at < 0) s->at += s->take->n; if (s->at < 0 || s->at >= s->take->n) s->at = 0; s->of[0] = s->of[1] = NULL; s->singing = s->lost = s->at_v = s->have = s->handed = 0; s->fade = s->mix = 0; s->from_beat = -1e9; s->on = 1; }
    const float to = want || !s->handed ? 1 / 480.f : -1 / 480.f;       /* back to the tape: first it is put where this is, then it takes over */
    for (int i = 0; i < n;) { if (!s->have) { block(s, p, s->out); s->have = 64; }
        const int m = n - i < s->have ? n - i : s->have; const float *y = s->out + 64 - s->have;
        for (int q = 0; q < m; q++) { s->wet += to; s->wet = s->wet < 0 ? 0 : s->wet > 1 ? 1 : s->wet; x[i + q] = want || !s->handed ? sqrtf(1 - s->wet) * x[i + q] + sqrtf(s->wet) * y[q] : (1 - s->wet) * x[i + q] + s->wet * y[q]; }
        s->have -= m; i += m; }
    if (want) s->handed = 0; else if (!s->handed) { if (s->wet >= 1) { int a = (int)lrint(s->at) - s->have; *head = a < 0 ? a + s->take->n : a; s->handed = 1; } } else if (s->wet <= 0) s->on = 0;
}
