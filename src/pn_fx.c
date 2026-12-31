/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "pn_fx.h"
#include <math.h>
#include "pn_scale.h"
#include <string.h>
const char *const fx_harmonies[FH_KINDS] = {"none", "a third over", "a fifth over", "third and fifth", "a sixth under", "an octave under"}, *const fx_arps[FA_KINDS] = {"up", "down", "up and down", "any"};
float fx_slow(float x) { return pl_fall(x); }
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
void fx_init(Fx *s) { memset(s, 0, sizeof *s); pr_init(&s->pr); prr_init(&s->rr); py_init(&s->py); pv_init(&s->pv); pg_init(&s->pg); po_init(&s->po); po_init(&s->deep); pl_init(&s->pl); wa_init(&s->wa); pt_start(&s->pt); pb_init(&s->pb); s->back = 0; atomic_store(&s->mid, 1); s->x.open = 1; pv_init(&s->x.pv); s->front = 2; atomic_store(&s->top, 440); atomic_store(&s->last, 220); s->mouth[0] = 500; s->mouth[1] = 1500; s->rng = 77; atomic_store(&s->hollow, .5f); }
void fx_quiet(Fx *s) { prr_init(&s->rr); py_init(&s->py); pv_init(&s->pv); pg_clear(&s->pg); po_init(&s->po); po_init(&s->deep); pl_init(&s->pl); for (int k = 0; k < WA_KINDS; k++) wa_clear(&s->wa, k); s->gain = 0; }
int fx_hiss(Fx *s, const FxParams *P, const float *in, float *top, int n)
{
    ph_process(&s->ph, in, n, s->pt.hz, P->ready, P->gate, top); atomic_store(&s->sib, s->ph.s); atomic_store(&s->mute, s->ph.u); return s->ph.held > 144;       /* 3 ms: a click is not an s */
}
void fx_listen(Fx *s, const FxParams *P, const Pn *in, unsigned at)
{
    FxNews *o = &s->news[s->back]; const PnHeard *h = pn_heard(in); unsigned mid = at - PN_WINDOW / 2; float hz = atomic_load(&s->hist[mid / 256 & 63]);       /* the note as it was in the middle of the window */
    PrParams R = P->R; R.hiss = atomic_load(&s->mute) > .5f; R.freeze = P->freeze; R.nplay = -1; if (P->from) { R.nplay = P->nplay > PR_VOICES ? PR_VOICES : P->nplay; memcpy(R.play, P->play, sizeof R.play); memcpy(R.vol, P->vol, sizeof R.vol); }
    const int fed = atomic_load(&s->fed); int many = fed || atomic_load(&s->many);
    /* only what an engine in use needs */
    if (P->resyn > 0) pr_analyse(&s->pr, &R, in, many ? -1 : hz, atomic_load(&s->hz), &o->r), o->r.follow = fed ? 0 : o->r.follow; else memset(&o->r, 0, sizeof o->r);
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
    if (!P->chords || P->deaf) { s->pt.hint = 0; s->chord = s->twos = s->twin = 0; atomic_store(&s->many, 0); for (int v = 0; v < PB_VOICES; v++) atomic_store(&s->note[v], v ? 0 : s->pt.out), atomic_store(&s->vol[v], !v); return; }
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
    /* two an octave apart: the first is there at once, the other once the even overtones have stood out for 27 ms, and until they don't */
    if (!P->octaves || s->chord || s->pt.hz <= 0) s->single = 0, s->twin = 0;
    else { if (s->single <= 0 || fabsf(log2f(s->pt.hz / s->single)) > .05f) s->since = 0, s->even = 0, s->twin = 0; s->single = s->pt.hz; s->since++; s->even += (pb_twin(&s->pb, s->pt.hz) - s->even) * (s->since < 24 ? 1.f / s->since : .02f); s->twin = s->since >= 10 && s->even > (s->pt.hz > 620 ? 1.3f : s->twin ? .1f : .3f);       /* from octaves and the same notes alone, played on a harmonica. High up there are few overtones to go by */ }
    atomic_store(&s->many, s->chord); for (int v = 0; v < PB_VOICES; v++) atomic_store(&s->note[v], s->chord ? s->pb.hz[v] : v > s->twin ? 0 : s->pt.out * (1 + v)), atomic_store(&s->vol[v], s->chord ? s->pb.amp[v] : v <= s->twin);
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
/* ---- A and B: one modulates the other. Any two sounds can, whatever they are made of: each is first brought to an even level, so it is
 * the depth that says how far, not how loud either is. FM is a short delay that the modulator moves, as a tape would be pulled */
const char *const fx_routes[FR_KINDS] = {"A + B: a mix", "A ring B", "A AM B", "B AM A", "A FM B", "B FM A", "A cross B", "A vocodes B", "B vocodes A", "you vocode A + B", "A into B", "B into A"};
static int closed(int q) { return q >= FL_INST; }
int fx_routed(int a, int b, int route) { if (a && b && a != b) { if (b == FL_FILT) return FR_A_IN_B; if (a == FL_FILT) return FR_B_IN_A; }       /* a filter is what the other goes through, whatever is asked */
    return !a || !b || a == b || (route == FR_A_IN_B && closed(b)) || (route == FR_B_IN_A && closed(a)) || (route == FR_A_IN_B && a == FL_VOC && b == FL_SYNTH) || (route == FR_B_IN_A && b == FL_VOC && a == FL_SYNTH) ? FR_MIX : route; }      /* an instrument has no way in. And the vocoder plays on the synth's oscillators, so it can't be what they are made of */
static float pull(const float *b, unsigned at, float d)
{
    if (d < 1) d = 1; int i = (int)d; float t = d - i, y0 = b[(at - i + 1) & 511], y1 = b[(at - i) & 511], y2 = b[(at - i - 1) & 511], y3 = b[(at - i - 2) & 511];
    return y1 + .5f * t * (y2 - y0 + t * (2 * y0 - 5 * y1 + 4 * y2 - y3 + t * (3 * (y1 - y2) + y3 - y0)));
}
static void meet(Fx *s, const FxParams *P, int route, const float *you, float A[2][64], float B[2][64], float heard[2][64], float o[2][64], int k)
{
    const float w_ = s->x.bal, ga = w_ > 0 ? 1 - w_ : 1, gb = w_ < 0 ? 1 + w_ : 1;
    float c = 1 - expf(-6.2832f * 100 * powf(160, P->tone) / 48000), far_ = 72 * P->depth * P->depth;
    if (route >= FR_A_VOC_B && route <= FR_YOU_VOC) {        /* one's spectrum on the other: 24 bands, as in the vocoder engine */
        const int w = route != FR_B_VOC_A, both = route == FR_YOU_VOC; float (*say)[64] = w ? A : B, (*on)[64] = w ? B : A; float x[64] = {0}, c[64] = {0}, v[64];
        for (int j = 0; j < k; j++) { x[j] = .5f * (say[0][j] + say[1][j]); c[j] = .5f * (on[0][j] + on[1][j]); if (both) x[j] = you[j], c[j] += .5f * (A[0][j] + A[1][j]); float z = fabsf(c[j]); s->x.e[w] += (z - s->x.e[w]) * (z > s->x.e[w] ? .02f : .0004f); c[j] *= .25f / (s->x.e[w] + .004f); }
        pv_process(&s->x.pv, x, c, 0, P->sing * s->ph.s, v, k);
        for (int j = 0; j < k; j++) { s->x.amt += (P->depth - s->x.amt) * .001f; s->x.plain += (P->plain - s->x.plain) * .001f; float d = s->x.amt, u = 1 - d + s->x.plain; o[0][j] = 1.6f * d * v[j] + u * (ga * A[0][j] + gb * B[0][j]); o[1][j] = 1.6f * d * v[j] + u * (ga * A[1][j] + gb * B[1][j]); }
        return; }
    for (int j = 0; j < k; j++) {
        s->x.amt += (P->depth - s->x.amt) * .001f; s->x.plain += (P->plain - s->x.plain) * .001f; s->x.d += (far_ - s->x.d) * .0005f; const float dp = s->x.amt, dry = s->x.plain;
        float al = A[0][j], ar = A[1][j], bl = B[0][j], br = B[1][j], l = 0, r = 0;
        if (heard) { l = heard[0][j]; r = heard[1][j]; if (dry > 0) { float *q = heard == A ? B[0] : A[0], *z = heard == A ? B[1] : A[1]; l += dry * q[j]; r += dry * z[j]; } o[0][j] = l; o[1][j] = r; continue; }
        float in[2] = {.5f * (al + ar), .5f * (bl + br)}, m[2]; for (int q = 0; q < 2; q++) { float z = fabsf(in[q]); s->x.e[q] += (z - s->x.e[q]) * (z > s->x.e[q] ? .02f : .0004f); float u = in[q]; if (route == FR_CROSS) u = s->x.back[q];
            u /= s->x.e[q] + .004f; u = u > 1.5f ? 1.5f : u < -1.5f ? -1.5f : u; s->x.m[q][0] += (u - s->x.m[q][0]) * c; s->x.m[q][1] += (s->x.m[q][0] - s->x.m[q][1]) * c; m[q] = s->x.m[q][1]; m[q] = m[q] > 1 ? 1 : m[q] < -1 ? -1 : m[q]; }
        if (route == FR_RING) { float q = 1.6f * dp, u = 1 - dp; float ea = s->x.e[0], eb = s->x.e[1], even = sqrtf((eb + 1e-5f) / (ea + .004f)); l = u * (ga * al + gb * bl) + q * al * m[1] * even; r = u * (ga * ar + gb * br) + q * ar * m[1] * even; }       /* as loud as the two between them, and silent when either is */
        else if (route == FR_A_AM_B) { float q = (1 + dp * m[0]) / (1 + .4f * dp); l = bl * q; r = br * q; } else if (route == FR_B_AM_A) { float q = (1 + dp * m[1]) / (1 + .4f * dp); l = al * q; r = ar * q; }
        else { const unsigned at = s->x.at++; s->x.line[0][0][at & 511] = al; s->x.line[0][1][at & 511] = ar; s->x.line[1][0][at & 511] = bl; s->x.line[1][1][at & 511] = br; float D = s->x.d + 2, da = D + s->x.d * m[1], db = D + s->x.d * m[0];
            if (route != FR_A_FM_B) { float p = pull(s->x.line[0][0], at, da), q = pull(s->x.line[0][1], at, da); l += p; r += q; s->x.back[0] = .5f * (p + q); }
            if (route != FR_B_FM_A) { float p = pull(s->x.line[1][0], at, db), q = pull(s->x.line[1][1], at, db); l += p; r += q; s->x.back[1] = .5f * (p + q); } }
        o[0][j] = l + dry * (ga * al + gb * bl); o[1][j] = r + dry * (ga * ar + gb * br);
    }
}
int fx_now(Fx *s, int rt) { if (s->x.route != rt && s->x.open <= .02f) { s->x.route = rt; memset(s->x.line, 0, sizeof s->x.line); memset(s->x.m, 0, sizeof s->x.m); s->x.back[0] = s->x.back[1] = 0; } return s->x.route; }
void fx_join(Fx *s, const FxParams *P, int rt, const float *you, float A[2][64], float B[2][64], float *l, float *r, int k)
{
    const int now = s->x.route, open = now == rt; float o[2][64];
    const float to = P->a && P->b && P->a != P->b ? P->balance : 0;      /* how much of each, where they are side by side */
    if (now) meet(s, P, now, you, A, B, now == FR_A_IN_B ? B : now == FR_B_IN_A ? A : NULL, o, k); else for (int c = 0; c < 2; c++) for (int j = 0; j < k; j++) o[c][j] = 0;
    for (int j = 0; j < k; j++) { float w = s->x.bal += (to - s->x.bal) * .002f; if (!now) { float ga = w > 0 ? 1 - w : 1, gb = w < 0 ? 1 + w : 1; o[0][j] = ga * A[0][j] + gb * B[0][j]; o[1][j] = ga * A[1][j] + gb * B[1][j]; }
        float u = s->x.open; if (open ? u < 1 : u > 0) { u += open ? .004f : -.004f; s->x.open = u < 0 ? 0 : u > 1 ? 1 : u; } l[j] = o[0][j] * s->x.open; r[j] = o[1][j] * s->x.open; }       /* 5 ms */
}
void fx_play(Fx *s, const FxParams *P, const float *in, float *L, float *R, float *const *feed, int n)
{
    for (int i = 0; i < n; i += 64) {
        int k = n - i < 64 ? n - i : 64; const float *const as = in + i; static _Thread_local float over[64], soft[64]; const float ph0 = s->ph.s, pu0 = s->ph.u; const int mute = fx_hiss(s, P, as, over, k); const float *x = as;
        if (P->soft > 0) { for (int j = 0; j < k; j++) { float t = (j + 1.f) / k; soft[j] = (as[j] - P->soft * (ph0 + (s->ph.s - ph0) * t) * over[j]) * (1 - .9f * P->soft * (pu0 + (s->ph.u - pu0) * t)); } x = soft; }       /* what the engines are given */
        static _Thread_local float syn[64], raw[64], voc[64], l[64], r[64], g[64];
        if (atomic_load(&s->mid) & 4) { s->front = atomic_exchange(&s->mid, s->front) & 3; prr_new(&s->rr, &s->news[s->front].r); py_newtable(&s->py, s->news[s->front].table); }
        const FxNews *w = &s->news[s->front]; s->pt.solo = !P->chords; s->pt.ease = s->pb.ease = P->ease; s->pt.firm = s->pb.firm = P->firm; s->pt.lo = s->pb.lo = P->lo; s->pt.hi = s->pb.hi = P->hi; pt_track(&s->pt, as, k, P->deaf ? 9 : P->gate); if (P->chords && !P->deaf) pb_process(&s->pb, as, k, s->pt.rms, P->gate); listen(s, P); if (mute) { /* only hidden: it goes on listening, so that a bright note taken for an s soon proves to be one */ s->pt.out = 0; for (int v = 0; v < PB_VOICES; v++) atomic_store(&s->note[v], 0); } if (s->ph.s < .25f || s->ph.held > 16800) s->br = s->pt.bright; unsigned at = atomic_load(&s->at) + k; atomic_store(&s->hist[at / 256 & 63], s->pt.out); atomic_store(&s->at, at);
        float hz = s->pt.out, one = 1, rms = s->pt.rms, to = rms > P->gate ? 1 : rms < .6f * P->gate ? 0 : s->gain > .5f; for (int j = 0; j < k; j++) { s->gain += (to - s->gain) * (to > s->gain ? .02f : .0015f); g[j] = s->gain; }
        const float *nh = &hz, *nv = &one; int nn = 1; if (P->from) nh = P->play, nv = P->vol, nn = P->nplay; else if (mute) one = 0; else if (s->chord) nh = s->pb.hz, nv = s->pb.amp, nn = PN_VOICES; else if (s->twin) { static const float full[2] = {1, 1}; s->both[0] = hz; s->both[1] = 2 * hz; nh = s->both; nv = full; nn = 2; }
        nn = score(s, P, &nh, &nv, nn, k); PyParams Y = P->Y; Y.follow = follow(s, P, x, k); for (int q = 0; q < 2; q++) s->mouth[q] += (w->form[q] > 0 ? w->form[q] - s->mouth[q] : 0) * .06f, Y.mouth[q] = s->mouth[q] * powf(2, P->R.formant / 12);
        float top = 60; for (int v = 0; v < nn; v++) if (nh[v] * powf(2, P->Y.octave) > top) top = nh[v] * powf(2, P->Y.octave); atomic_store(&s->top, top); atomic_store(&s->hz, hz); atomic_store(&s->bright, s->br); atomic_store(&s->loud, rms); { float t = atomic_load(&s->slow) + P->wave * k / 48000; atomic_store(&s->slow, t - floorf(t)); }
        float smooth = s->pt.out > 0 ? s->pt.out * .22f : 60; smooth = (smooth < 22 ? 22 : smooth > 70 ? 70 : smooth) * 6.2832f / 48000;        /* slower for a low note, whose own waves would pass for a flutter */
        for (int j = 0; j < k; j++) { s->env += (fabsf(as[j]) - s->env) * smooth; s->ea += (s->env - s->ea) * smooth; s->eb += (s->ea - s->eb) * .0025f; float u = s->ea - s->eb; s->ed += (u * u - s->ed) * .0006f; s->em += (s->eb - s->em) * .0006f; }       /* rough: how much the loudness flutters, 20 to 70 times a second */
        { float q = s->em > 1e-4f ? 5 * sqrtf(s->ed) / s->em - .12f : 0; atomic_store(&s->rough, q < 0 ? 0 : q > 1 ? 1 : q); } if (hz > 0) atomic_store(&s->last, hz);
        int hit = struck(s, P->gate, k); if (hit) s->pt.fresh = 30; s->tongue = hit ? 0 : s->tongue < 1 << 20 ? s->tongue + k : s->tongue; Y.hit = (hit ? ~0u : 0) | (P->from == FX_PLAYED ? P->struck : 0);
        /* the resynthesis slides too: its one note, on the way */
        if (hz <= 0 || P->from) s->slid = 0; else if (s->slid <= 0 || Y.glide <= 0) s->slid = s->said = hz, s->quick = 0;
        else { if (fabsf(log2f(hz / s->said)) > .06f) s->said = hz, s->quick = Y.onlyslur && s->tongue < 48000 * .08f; if (hit && Y.onlyslur) s->quick = 1; s->slid *= powf(hz / s->slid, s->quick ? .5f : 1 - expf(-3.f * k / (48000 * py_slide(Y.glide)))); }
        const float want[4] = {P->own, P->resyn, P->synth, P->voc}; float d[4], v[4]; for (int q = 0; q < 4; q++) v[q] = s->lv[q], d[q] = (want[q] - v[q]) * .2f / k;
        float live = s->gain * rms; static _Thread_local float E[FL_N][2][64], in2[64]; memset(E, 0, sizeof E); memset(syn, 0, sizeof syn); memset(raw, 0, sizeof raw); memset(voc, 0, sizeof voc); memset(l, 0, sizeof l); memset(r, 0, sizeof r);
        const int rt = fx_routed(P->a, P->b, P->route), now = fx_now(s, rt), src = now == FR_A_IN_B ? P->a : now == FR_B_IN_A ? P->b : 0, dst = now == FR_A_IN_B ? P->b : now == FR_B_IN_A ? P->a : 0; int played = 0; atomic_store(&s->fed, dst == FL_RESYN);
        for (int step = src ? 0 : 1; step < FL_N; step++) { const int q = step ? step : src; if (step && q == src) continue;
            const float *sound = x; if (q == dst) { for (int j = 0; j < k; j++) in2[j] = .5f * (E[src][0][j] + E[src][1][j]); sound = in2; }
            if (q == FL_RESYN && dst == FL_RESYN) { const unsigned from = atomic_load(&s->at) - k; for (int j = 0; j < k; j++) s->alt[(from + j) & 8191] = in2[j]; }
            if (q == FL_RESYN && (want[1] > 0 || v[1] > 1e-4f)) { prr_render(&s->rr, &w->r, live, dst == FL_RESYN ? 0 : s->slid > 0 ? s->slid : hz, l, r, k);
                /* the octaves under it, made of the sound itself, so that they come sooner; or of the resynthesis, if that is at another pitch */
                const float *u = P->R.sub; if (u[0] + u[1] + u[2] > 0 || s->deep.lev[0] + s->deep.lev[1] + s->deep.lev[2] > 1e-4f) { PoParams o = {.under = {u[0], u[1], u[2]}, .tone = .75f}; float y[64], z[64] = {0}; const int made = dst == FL_RESYN || P->R.pitch != 0 || P->from || P->freeze || P->R.pull > 0; for (int j = 0; j < k; j++) y[j] = made ? .5f * (l[j] + r[j]) : x[j] * g[j]; po_process(&s->deep, &o, y, z, k); for (int j = 0; j < k; j++) l[j] += z[j], r[j] += z[j]; }
                for (int j = 0; j < k; j++) { float t = v[1] + d[1] * j; E[q][0][j] = l[j] * t; E[q][1][j] = r[j] * t; }
                /* an s has no partials, and the closer listening is late for it: it goes through as it came, until that has caught up */
                if (dst != FL_RESYN && !P->from && !P->freeze && (pu0 > .01f || s->ph.u > .01f)) { const float gone = (14400 - s->ph.held) / 4800.f, br = (P->R.breath < 1.2f ? P->R.breath : 1.2f) * (gone < 0 ? 0 : gone > 1 ? 1 : gone); for (int j = 0; j < k; j++) { float y = x[j] * (pu0 + (s->ph.u - pu0) * (j + 1.f) / k) * (v[1] + d[1] * j) * br; E[q][0][j] += y; E[q][1][j] += y; } } }
            if ((q == FL_SYNTH || q == FL_VOC) && !played && (want[2] > 0 || v[2] > 1e-4f || want[3] > 0 || v[3] > 1e-4f)) { played = 1; if (dst == FL_SYNTH) Y.wave = PY_THRU; py_process(&s->py, &Y, nh, nv, nn, live, s->br, dst == FL_SYNTH ? sound : x, syn, raw, k); }
            if (q == FL_SYNTH) for (int j = 0; j < k; j++) E[q][0][j] = E[q][1][j] = (syn[j] + (dst == FL_SYNTH || P->from || P->freeze ? 0 : P->spit * x[j] * (pu0 + (s->ph.u - pu0) * (j + 1.f) / k))) * (v[2] + d[2] * j);
            if (q == FL_VOC && (want[3] > 0 || v[3] > 1e-4f)) { if (q == dst) for (int j = 0; j < k; j++) { float o = fabsf(in2[j]); s->x.e[0] += (o - s->x.e[0]) * (o > s->x.e[0] ? .02f : .0004f); in2[j] *= .25f / (s->x.e[0] + .004f); }       /* at an even level, as the oscillators are */
                pv_process(&s->pv, x, q == dst ? in2 : raw, P->R.formant, P->sing * s->ph.s, voc, k); for (int j = 0; j < k; j++) voc[j] *= g[j], E[q][0][j] = E[q][1][j] = voc[j] * (v[3] + d[3] * j); }
            if (q >= FL_INST && P->inst) { int t = q - FL_INST; float to = P->instr[t], v0 = s->x.iv[t], dv = (to - v0) * .2f / k; if (to > 0 || v0 > 1e-4f) { P->inst(t, nh, nv, nn, live, s->br, Y.hit, E[q][0], E[q][1], k); for (int j = 0; j < k; j++) { float u = v0 + dv * j, y = P->from || P->freeze ? 0 : P->spit * x[j] * (pu0 + (s->ph.u - pu0) * (j + 1.f) / k); E[q][0][j] = (E[q][0][j] + y) * u; E[q][1][j] = (E[q][1][j] + y) * u; } s->x.iv[t] = v0 + dv * k; } }
            if (q == FL_FILT) { float v0 = s->x.filt, dv = (P->filt - v0) * .2f / k, note = 0; if (P->filt > 0 || v0 > 1e-4f) { for (int j = 0; j < k; j++) { E[q][0][j] = q == dst ? E[src][0][j] : x[j]; E[q][1][j] = q == dst ? E[src][1][j] : x[j]; } for (int i_ = 0; i_ < nn && note < 20; i_++) note = nh[i_];
                    pl_process(&s->pl, &P->V, x, 0, note, s->gain > .5f, Y.hit != 0, E[q][0], E[q][1], k); for (int j = 0; j < k; j++) { E[q][0][j] *= v0 + dv * j; E[q][1][j] *= v0 + dv * j; } s->x.filt = v0 + dv * k; } }
            if (q == FL_OCT) { float v0 = s->x.oct, dv = (P->oct - v0) * .2f / k; if (P->oct > 0 || v0 > 1e-4f) { po_process(&s->po, &P->O, sound, E[q][0], k); for (int j = 0; j < k; j++) E[q][1][j] = E[q][0][j] *= v0 + dv * j; s->x.oct = v0 + dv * k; } }
            if (q >= FL_WASH && q < FL_INST) { const int w_ = q - FL_WASH; WaParams wp = P->wp[w_]; wp.pos += wp.inc * i; wp.light = P->light; wa_process(&s->wa, w_, &wp, P->wash[w_], sound, s->chord || s->twin || mute ? 0 : hz, Y.hit != 0 && !mute, P->freeze, E[q][0], E[q][1], k); }
            if (q == FL_GRAINS) { PgParams G = P->G; G.hold = P->freeze; if (P->light && G.dense > (P->light > 1 ? .6f : .75f)) G.dense = P->light > 1 ? .6f : .75f; if (G.tick >= 0) G.tick = G.tick >= i && G.tick < i + k ? G.tick - i : -1; pg_process(&s->pg, &G, sound, E[q][0], E[q][1], k); } }
        if (feed) for (int j = 0; j < k; j++) { feed[FX_OWN][i + j] = as[j], feed[FX_RESYN][i + j] = .5f * (l[j] + r[j]), feed[FX_SYNTH][i + j] = syn[j], feed[FX_VOC][i + j] = voc[j]; }
        static _Thread_local float o[2][64], rest[2][64]; const int first = P->a; for (int c = 0; c < 2; c++) for (int j = 0; j < k; j++) { rest[c][j] = 0; for (int q = 1; q < FL_N; q++) if (q != first) rest[c][j] += E[q][c][j]; }
        fx_join(s, P, rt, x, E[first], now ? E[P->b] : rest, o[0], o[1], k);
        for (int j = 0; j < k; j++) { float a = as[j] * (v[0] + d[0] * j); L[i + j] += a + o[0][j]; R[i + j] += a + o[1][j]; }
        for (int q = 0; q < 4; q++) s->lv[q] = v[q] + d[q] * k;
    }
}
