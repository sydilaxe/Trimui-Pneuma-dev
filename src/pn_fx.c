/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "pn_fx.h"
#include <math.h>
#include <string.h>
void fx_init(Fx *s) { memset(s, 0, sizeof *s); pr_init(&s->pr); prr_init(&s->rr); py_init(&s->py); pv_init(&s->pv); pg_init(&s->pg); pt_start(&s->pt); pb_init(&s->pb); s->back = 0; atomic_store(&s->mid, 1); s->front = 2; atomic_store(&s->top, 440); atomic_store(&s->last, 220); }
void fx_quiet(Fx *s) { prr_init(&s->rr); py_init(&s->py); pv_init(&s->pv); pg_clear(&s->pg); s->gain = 0; }
void fx_listen(Fx *s, const FxParams *P, const Pn *in, unsigned at)
{
    FxNews *o = &s->news[s->back]; const PnHeard *h = pn_heard(in); unsigned mid = at - PN_WINDOW / 2; float hz = atomic_load(&s->hist[mid / 256 & 63]);       /* the note as it was in the middle of the window */
    PrParams R = P->R; R.freeze = P->freeze; R.nplay = -1; if (P->from) { R.nplay = P->nplay > PR_VOICES ? PR_VOICES : P->nplay; memcpy(R.play, P->play, sizeof R.play); memcpy(R.vol, P->vol, sizeof R.vol); }
    int many = atomic_load(&s->many);
    pr_analyse(&s->pr, &R, in, many ? -1 : hz, atomic_load(&s->hz), &o->r);
    float f0 = hz; if (many) { f0 = 0; for (int v = 0; v < PN_VOICES; v++) if (h->hz[v] > 0 && (!f0 || h->hz[v] < f0)) f0 = h->hz[v]; }
    py_wave(&s->wave, P->freeze ? 0 : in, f0, atomic_load(&s->top), o->table);
    s->noise = h->level > 0 && !h->n ? s->noise + 1 : 0; o->noise = s->noise >= 4; o->two = h->n > 1;
    memcpy(o->hz, h->hz, sizeof o->hz); memcpy(o->amp, h->amp, sizeof o->amp);
    s->back = atomic_exchange(&s->mid, s->back | 4) & 3;
}
#ifndef START
#define START .55f
#endif
#ifndef ONE
#define ONE .9f
#endif
#define AFTER 18                       /* looks of 2.7 ms */
/* one note or several? The tracker is quick but knows only one; the bank hears many, a little later. If the one explains nearly all that sounds, it is one,
 * and all its partials together say how high. If not, it was a chord's common period, or the last note still ringing under the new one */
static void listen(Fx *s, const FxParams *P)
{
    if (s->pb.looks == s->seen) return;
    s->seen = s->pb.looks; float better = 0, one = s->pt.hz > 0 ? pb_explains(&s->pb, s->pt.hz, &better) : 0, a = 0, f = 0; for (int v = 0; v < PB_VOICES; v++) if (s->pb.hz[v] > 0 && s->pb.amp[v] > a) a = s->pb.amp[v], f = s->pb.hz[v];
    if (f > 0 && s->pt.hz > 0) { float q = f / s->pt.hz, k = rintf(q); if (k >= 2 && fabsf(q - k) < .1f * k) f = 0; }       /* only its overtone: no news */
    s->pt.hint = one > .8f ? better : f; const FxNews *w = &s->news[s->front];
    s->unsure = s->pb.n < 2 ? 0 : w->two ? 1 : s->unsure + 1;                      /* a chord may start at once, but the slower ear has to agree within 100 ms */
    int two = P->chords && s->pb.n > 1 && one < .8f && s->pb.pure > (s->chord ? .4f : START) && !w->noise && s->unsure < 38; s->twos = two ? s->twos + 1 : s->twos > 0 ? (s->twos > 24 ? 24 : s->twos) - 2 : 0; if (s->twos < 0) s->twos = 0;
    /* the filters ring on from where a sliding note has just been; the tracker doesn't. While the wave repeats exactly it is one note, and just after it a chord has to last a little to be believed */
    if (s->pt.sure > ONE && s->pt.hz > 0 && s->pt.miss == 0) s->alone = AFTER; else if (s->alone > 0) s->alone--;
    if (s->alone == AFTER) s->twos = 0;
    if (s->twos >= (s->alone > 0 ? AFTER : s->pt.hz > 0 ? 6 : 1)) s->chord = 1; else if (!s->twos) s->chord = 0;
    atomic_store(&s->many, s->chord); for (int v = 0; v < PB_VOICES; v++) atomic_store(&s->note[v], s->chord ? s->pb.hz[v] : v ? 0 : s->pt.out), atomic_store(&s->vol[v], s->chord ? s->pb.amp[v] : !v);
}
void fx_play(Fx *s, const FxParams *P, const float *in, float *L, float *R, float *const *feed, int n)
{
    for (int i = 0; i < n; i += 64) {
        int k = n - i < 64 ? n - i : 64; const float *x = in + i; static _Thread_local float syn[64], raw[64], voc[64], l[64], r[64], g[64];
        if (atomic_load(&s->mid) & 4) { s->front = atomic_exchange(&s->mid, s->front) & 3; prr_new(&s->rr, &s->news[s->front].r); py_newtable(&s->py, s->news[s->front].table); }
        const FxNews *w = &s->news[s->front]; pt_track(&s->pt, x, k, P->gate); pb_process(&s->pb, x, k, s->pt.rms, P->gate); listen(s, P); unsigned at = atomic_load(&s->at) + k; atomic_store(&s->hist[at / 256 & 63], s->pt.out); atomic_store(&s->at, at);
        float hz = s->pt.out, one = 1, rms = s->pt.rms, to = rms > P->gate ? 1 : rms < .6f * P->gate ? 0 : s->gain > .5f; for (int j = 0; j < k; j++) { s->gain += (to - s->gain) * (to > s->gain ? .02f : .0015f); g[j] = s->gain; }
        const float *nh = &hz, *nv = &one; int nn = 1; if (P->from) nh = P->play, nv = P->vol, nn = P->nplay; else if (s->chord) nh = s->pb.hz, nv = s->pb.amp, nn = PN_VOICES;
        float top = 60; for (int v = 0; v < nn; v++) if (nh[v] * powf(2, P->Y.octave) > top) top = nh[v] * powf(2, P->Y.octave); atomic_store(&s->top, top); atomic_store(&s->hz, hz); atomic_store(&s->bright, s->pt.bright); atomic_store(&s->loud, rms); if (hz > 0) atomic_store(&s->last, hz);
        const float want[4] = {P->own, P->resyn, P->synth, P->voc}; float d[4], v[4]; for (int q = 0; q < 4; q++) v[q] = s->lv[q], d[q] = (want[q] - v[q]) * .2f / k;
        memset(syn, 0, sizeof syn); memset(raw, 0, sizeof raw); memset(voc, 0, sizeof voc); memset(l, 0, sizeof l); memset(r, 0, sizeof r);
        float live = s->gain * rms;
        if (want[1] > 0 || v[1] > 1e-4f) prr_render(&s->rr, &w->r, live, hz, l, r, k);
        if (want[2] > 0 || v[2] > 1e-4f || want[3] > 0 || v[3] > 1e-4f) py_process(&s->py, &P->Y, nh, nv, nn, live, s->pt.bright, x, syn, raw, k);
        if (want[3] > 0 || v[3] > 1e-4f) pv_process(&s->pv, x, raw, P->R.formant, voc, k);
        for (int j = 0; j < k; j++) { float t[4]; for (int q = 0; q < 4; q++) t[q] = v[q] + d[q] * j; float a = x[j] * t[0], b = syn[j] * t[2], c = voc[j] * g[j] * t[3]; L[i + j] += a + b + c + l[j] * t[1]; R[i + j] += a + b + c + r[j] * t[1];
            if (feed) feed[FX_OWN][i + j] = x[j], feed[FX_RESYN][i + j] = .5f * (l[j] + r[j]), feed[FX_SYNTH][i + j] = syn[j], feed[FX_VOC][i + j] = voc[j] * g[j]; }
        for (int q = 0; q < 4; q++) s->lv[q] = v[q] + d[q] * k;
        PgParams G = P->G; G.hold = P->freeze; pg_process(&s->pg, &G, x, L + i, R + i, k);
    }
}
