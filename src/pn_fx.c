/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "pn_fx.h"
#include <math.h>
#include "pn_scale.h"
#include <string.h>
const char *const fx_harmonies[FH_KINDS] = {"none", "a third over", "a fifth over", "third and fifth", "a sixth under", "an octave under"}, *const fx_arps[FA_KINDS] = {"up", "down", "up and down", "any"};
float fx_slow(float x) { return x <= 0 ? 0 : .005f * powf(1000, x); }
/* the envelope follower: the loudness of what comes in, in dB from 0 to 1, moving no faster than its slew (the time it takes from one end to the other) */
static float follow(Fx *s, const FxParams *P, const float *x, int k)
{
    for (int j = 0; j < k; j++) { float a = fabsf(x[j]); s->peak += (a - s->peak) * (a > s->peak ? .04f : .0007f); }
    float to = (20 * log10f(s->peak + 1e-6f) + 24 + 48 * P->sens) / 42, y = atomic_load(&s->follow), d, t; to = to < 0 ? 0 : to > 1 ? 1 : to;
    d = to - y; t = d > 0 ? py_rise(P->up) : fx_slow(P->down); if (t > 0) { float m = k / (48000 * t); d = d > m ? m : d < -m ? -m : d; }
    atomic_store(&s->follow, y += d); return y;
}
/* a note struck: the loudness (smoothed over the note's own waves) comes up quickly from a dip, however shallow. A flutter or a growl is not a row of
 * notes, so then the dip has to be deep */
static int struck(Fx *s, float gate, int k)
{
    float L = 20 * log10f(s->ea * 1.5f + 1e-6f), t = k / 48000.f; int hit = 0; s->growl += (atomic_load(&s->rough) - s->growl) * t * 4;
    if (s->hold > 0) { s->hold -= t; if (L > s->low) s->low = L; } else { s->low += 25 * t; if (L < s->low) s->low = L; if (L > s->was && L - s->low > (s->growl > .3f ? 14 : 4.5f) && L > 20 * log10f(gate + 1e-6f)) hit = 1, s->hold = .06f, s->low = L; }
    s->was = L; if (hit) atomic_fetch_add(&s->hits, 1); return hit;
}
void fx_init(Fx *s) { memset(s, 0, sizeof *s); pr_init(&s->pr); prr_init(&s->rr); py_init(&s->py); pv_init(&s->pv); pg_init(&s->pg); pt_start(&s->pt); pb_init(&s->pb); s->back = 0; atomic_store(&s->mid, 1); s->front = 2; atomic_store(&s->top, 440); atomic_store(&s->last, 220); s->mouth[0] = 500; s->mouth[1] = 1500; s->rng = 77; atomic_store(&s->hollow, .5f); }
void fx_quiet(Fx *s) { prr_init(&s->rr); py_init(&s->py); pv_init(&s->pv); pg_clear(&s->pg); s->gain = 0; }
void fx_listen(Fx *s, const FxParams *P, const Pn *in, unsigned at)
{
    FxNews *o = &s->news[s->back]; const PnHeard *h = pn_heard(in); unsigned mid = at - PN_WINDOW / 2; float hz = atomic_load(&s->hist[mid / 256 & 63]);       /* the note as it was in the middle of the window */
    PrParams R = P->R; R.freeze = P->freeze; R.nplay = -1; if (P->from) { R.nplay = P->nplay > PR_VOICES ? PR_VOICES : P->nplay; memcpy(R.play, P->play, sizeof R.play); memcpy(R.vol, P->vol, sizeof R.vol); }
    int many = atomic_load(&s->many);
    /* only what an engine in use needs */
    if (P->resyn > 0) pr_analyse(&s->pr, &R, in, many ? -1 : hz, atomic_load(&s->hz), &o->r); else memset(&o->r, 0, sizeof o->r);
    float f0 = hz; if (many) { f0 = 0; for (int v = 0; v < PN_VOICES; v++) if (h->hz[v] > 0 && (!f0 || h->hz[v] < f0)) f0 = h->hz[v]; }
    if ((P->synth > 0 || P->voc > 0) && (P->Y.wave == PY_SOURCE || (P->Y.mix2 > 0 && P->Y.wave2 == PY_SOURCE) || P->Y.morph > .74f)) py_wave(&s->wave, P->freeze ? 0 : in, f0, atomic_load(&s->top), o->table, P->keep);
    s->noise = h->level > 0 && !h->n ? s->noise + 1 : 0; o->noise = s->noise >= 4; o->two = h->n > 1;
    memcpy(o->form, h->form, sizeof o->form);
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
    if (!P->chords || P->deaf) { s->pt.hint = 0; s->chord = s->twos = 0; atomic_store(&s->many, 0); for (int v = 0; v < PB_VOICES; v++) atomic_store(&s->note[v], v ? 0 : s->pt.out), atomic_store(&s->vol[v], !v); return; }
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
    if (one > .8f && s->alone == AFTER) {                                              /* hollow: the odd harmonics over the even ones, as in a clarinet or a mute */
        float odd = 1e-9f, even = 1e-9f; for (int i = 0; i < s->pb.np; i++) { int k = (int)lrintf(s->pb.pf[i] / better); if (k >= 2 && k <= 7) { if (k & 1) odd += s->pb.pa[i]; else even += s->pb.pa[i]; } }
        float q = odd + even > .01f * s->pt.rms ? odd / (odd + even) : .5f, was = atomic_load(&s->hollow); atomic_store(&s->hollow, was + (q - was) * .08f); }
    atomic_store(&s->many, s->chord); for (int v = 0; v < PB_VOICES; v++) atomic_store(&s->note[v], s->chord ? s->pb.hz[v] : v ? 0 : s->pt.out), atomic_store(&s->vol[v], s->chord ? s->pb.amp[v] : !v);
}
/* a note so many steps of the scale from another, in semitones */
static int steps(int scale, int key, int note, int n) { int k = ps_snap(scale ? scale : 1, key, note), d = n < 0 ? -1 : 1, x = k; for (int c = 0; c != n;) { x += d; if (x < 1 || x > 126) break; if (ps_snap(scale ? scale : 1, key, x) == x) c += d; } return x - k; }
/* the notes for the synth: those given, with others in the key; then all together, or one after another */
static int score(Fx *s, const FxParams *P, const float **hz, const float **vol, int n, int k)
{
    static const signed char add[FH_KINDS][2] = {{0, 0}, {2, 0}, {4, 0}, {2, 4}, {-5, 0}, {-7, 0}}; static _Thread_local float h[PY_VOICES], v[PY_VOICES], ah[2], av[2];
    if (!P->harmony && P->arp <= 0) return n;
    memset(h, 0, sizeof h); memset(v, 0, sizeof v); int m = n > PY_VOICES ? PY_VOICES : n; memcpy(h, *hz, m * sizeof *h); memcpy(v, *vol, m * sizeof *v);
    if (P->harmony) for (int i = 0; i < m && i < PN_VOICES; i++) { float f = (*hz)[i]; if (f < 20) { s->near[i] = 0; continue; }
        float at = 69 + 12 * log2f(f / 440); if (!s->near[i] || fabsf(at - s->near[i]) > .65f) s->near[i] = (int)lrintf(at);        /* held through a bend or a vibrato */
        for (int q = 0; q < 2; q++) if (add[P->harmony][q]) for (int j = PY_VOICES - 1 - i - q * 2; j >= m || (j >= 0 && h[j] < 20); j--) if (h[j] < 20) { h[j] = f * powf(2, steps(P->R.scale, P->R.key, s->near[i], add[P->harmony][q]) / 12.f); v[j] = .85f * v[i]; break; } }
    *hz = h; *vol = v; if (P->arp <= 0) return PY_VOICES;
    int o[PY_VOICES], c = 0; for (int i = 0; i < PY_VOICES; i++) if (h[i] > 20) { int j = c++; for (; j > 0 && h[o[j - 1]] > h[i]; j--) o[j] = o[j - 1]; o[j] = i; }       /* lowest first */
    if (!c) s->beat = 1; else if ((s->beat += k * P->arp / 48000) >= 1) { s->beat = s->beat >= 2 ? 0 : s->beat - 1; s->step++; s->rng = s->rng * 1664525u + 1013904223u; }
    ah[0] = ah[1] = av[0] = av[1] = 0; if (c && s->beat < .6f) { int t = s->step & 0xffffff, z = c > 1 ? 2 * c - 2 : 1, i = P->order == FA_DOWN ? c - 1 - t % c : P->order == FA_BOTH ? (t % z < c ? t % z : z - t % z) : P->order == FA_ANY ? (int)((s->rng >> 16) % c) : t % c; ah[t & 1] = h[o[i]]; av[t & 1] = v[o[i]]; }
    *hz = ah; *vol = av; return 2;
}
void fx_play(Fx *s, const FxParams *P, const float *in, float *L, float *R, float *const *feed, int n)
{
    for (int i = 0; i < n; i += 64) {
        int k = n - i < 64 ? n - i : 64; const float *x = in + i; static _Thread_local float syn[64], raw[64], voc[64], l[64], r[64], g[64];
        if (atomic_load(&s->mid) & 4) { s->front = atomic_exchange(&s->mid, s->front) & 3; prr_new(&s->rr, &s->news[s->front].r); py_newtable(&s->py, s->news[s->front].table); }
        const FxNews *w = &s->news[s->front]; s->pt.solo = !P->chords; s->pt.lo = s->pb.lo = P->lo; s->pt.hi = s->pb.hi = P->hi; pt_track(&s->pt, x, k, P->deaf ? 9 : P->gate); if (P->chords && !P->deaf) pb_process(&s->pb, x, k, s->pt.rms, P->gate); listen(s, P); unsigned at = atomic_load(&s->at) + k; atomic_store(&s->hist[at / 256 & 63], s->pt.out); atomic_store(&s->at, at);
        float hz = s->pt.out, one = 1, rms = s->pt.rms, to = rms > P->gate ? 1 : rms < .6f * P->gate ? 0 : s->gain > .5f; for (int j = 0; j < k; j++) { s->gain += (to - s->gain) * (to > s->gain ? .02f : .0015f); g[j] = s->gain; }
        const float *nh = &hz, *nv = &one; int nn = 1; if (P->from) nh = P->play, nv = P->vol, nn = P->nplay; else if (s->chord) nh = s->pb.hz, nv = s->pb.amp, nn = PN_VOICES;
        nn = score(s, P, &nh, &nv, nn, k); PyParams Y = P->Y; Y.follow = follow(s, P, x, k); for (int q = 0; q < 2; q++) s->mouth[q] += (w->form[q] > 0 ? w->form[q] - s->mouth[q] : 0) * .06f, Y.mouth[q] = s->mouth[q] * powf(2, P->R.formant / 12);
        float top = 60; for (int v = 0; v < nn; v++) if (nh[v] * powf(2, P->Y.octave) > top) top = nh[v] * powf(2, P->Y.octave); atomic_store(&s->top, top); atomic_store(&s->hz, hz); atomic_store(&s->bright, s->pt.bright); atomic_store(&s->loud, rms); { float t = atomic_load(&s->slow) + P->wave * k / 48000; atomic_store(&s->slow, t - floorf(t)); }
        float smooth = s->pt.out > 0 ? s->pt.out * .22f : 60; smooth = (smooth < 22 ? 22 : smooth > 70 ? 70 : smooth) * 6.2832f / 48000;        /* slower for a low note, whose own waves would pass for a flutter */
        for (int j = 0; j < k; j++) { s->env += (fabsf(x[j]) - s->env) * smooth; s->ea += (s->env - s->ea) * smooth; s->eb += (s->ea - s->eb) * .0025f; float u = s->ea - s->eb; s->ed += (u * u - s->ed) * .0006f; s->em += (s->eb - s->em) * .0006f; }       /* rough: how much the loudness flutters, 20 to 70 times a second */
        { float q = s->em > 1e-4f ? 5 * sqrtf(s->ed) / s->em - .12f : 0; atomic_store(&s->rough, q < 0 ? 0 : q > 1 ? 1 : q); } if (hz > 0) atomic_store(&s->last, hz);
        int hit = struck(s, P->gate, k); if (hit) s->pt.fresh = 30; s->tongue = hit ? 0 : s->tongue < 1 << 20 ? s->tongue + k : s->tongue; Y.hit = (hit ? ~0u : 0) | (P->from == FX_PLAYED ? P->struck : 0);
        /* the resynthesis slides too: its one note, on the way */
        if (hz <= 0 || P->from) s->slid = 0; else if (s->slid <= 0 || Y.glide <= 0) s->slid = s->said = hz, s->quick = 0;
        else { if (fabsf(log2f(hz / s->said)) > .06f) s->said = hz, s->quick = Y.onlyslur && s->tongue < 48000 * .08f; if (hit && Y.onlyslur) s->quick = 1; s->slid *= powf(hz / s->slid, s->quick ? .5f : 1 - expf(-3.f * k / (48000 * py_slide(Y.glide)))); }
        const float want[4] = {P->own, P->resyn, P->synth, P->voc}; float d[4], v[4]; for (int q = 0; q < 4; q++) v[q] = s->lv[q], d[q] = (want[q] - v[q]) * .2f / k;
        memset(syn, 0, sizeof syn); memset(raw, 0, sizeof raw); memset(voc, 0, sizeof voc); memset(l, 0, sizeof l); memset(r, 0, sizeof r);
        float live = s->gain * rms;
        if (want[1] > 0 || v[1] > 1e-4f) prr_render(&s->rr, &w->r, live, s->slid > 0 ? s->slid : hz, l, r, k);
        if (want[2] > 0 || v[2] > 1e-4f || want[3] > 0 || v[3] > 1e-4f) py_process(&s->py, &Y, nh, nv, nn, live, s->pt.bright, x, syn, raw, k);
        if (want[3] > 0 || v[3] > 1e-4f) pv_process(&s->pv, x, raw, P->R.formant, voc, k);
        for (int j = 0; j < k; j++) { float t[4]; for (int q = 0; q < 4; q++) t[q] = v[q] + d[q] * j; float a = x[j] * t[0], b = syn[j] * t[2], c = voc[j] * g[j] * t[3]; L[i + j] += a + b + c + l[j] * t[1]; R[i + j] += a + b + c + r[j] * t[1];
            if (feed) feed[FX_OWN][i + j] = x[j], feed[FX_RESYN][i + j] = .5f * (l[j] + r[j]), feed[FX_SYNTH][i + j] = syn[j], feed[FX_VOC][i + j] = voc[j] * g[j]; }
        for (int q = 0; q < 4; q++) s->lv[q] = v[q] + d[q] * k;
        PgParams G = P->G; G.hold = P->freeze; pg_process(&s->pg, &G, x, L + i, R + i, k);
    }
}
