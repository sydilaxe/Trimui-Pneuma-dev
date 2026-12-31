/* SPDX-License-Identifier: GPL-3.0-or-later */
/* pn_fx - the synthesis effect: a sound, and up to four things made of it, mixed. What is heard is made in the audio thread from the sound as it
 * comes in; a second thread listens more closely, a moment behind, and only steers. No allocation, locks or files. */
#pragma once
#include "pn_bank.h"
#include "pn_grain.h"
#include "pn_hiss.h"
#include "pn_filt.h"
#include "pn_oct.h"
#include "pn_resyn.h"
#include "pn_synth.h"
#include "pn_track.h"
#include "pn_voc.h"
#include "pn_wash.h"
#include <stdatomic.h>
#include <stdint.h>
enum { FX_HEARD, FX_PLAYED, FX_DRONE };                               /* where the notes come from */
enum { FH_NONE, FH_THIRD, FH_FIFTH, FH_TRIAD, FH_SIXTH, FH_OCTAVE, FH_KINDS };       /* notes added in the key, over each note; the sixth and the octave under it */
enum { FA_UP, FA_DOWN, FA_BOTH, FA_ANY, FA_KINDS };
extern const char *const fx_harmonies[FH_KINDS], *const fx_arps[FA_KINDS];
enum { FX_RESYN, FX_SYNTH, FX_VOC, FX_OWN, FX_FEEDS };               /* mono feeds beside the mix */
/* the two engines, A and B, and what they do to each other */
enum { FL_NONE, FL_RESYN, FL_SYNTH, FL_VOC, FL_GRAINS, FL_OCT, FL_FILT, FL_WASH, FL_INST = FL_WASH + WA_KINDS, FL_INST2, FL_N };       /* WASH: pn_wash's five, in its order; INST: a played instrument, for A and for B */
enum { FR_MIX, FR_RING, FR_A_AM_B, FR_B_AM_A, FR_A_FM_B, FR_B_FM_A, FR_CROSS, FR_A_VOC_B, FR_B_VOC_A, FR_YOU_VOC, FR_A_IN_B, FR_B_IN_A, FR_KINDS };      /* the first modulates the second; IN: the second works on the first in place of the sound */
extern const char *const fx_routes[FR_KINDS];
/* an instrument: which of the two, its notes, how loud and bright the sound is, the notes struck now (bits). Added to l and r */
typedef void FxInst(int which, const float *hz, const float *vol, int notes, float loud, float bright, unsigned hit, float *l, float *r, int n);
typedef struct {
    float own, resyn, synth, voc;      /* how much of each; the texture's is G.amount */
    PrParams R; PyParams Y; PgParams G; PoParams O; float oct; PlParams V; float filt; int light; WaParams wp[WA_KINDS]; float wash[WA_KINDS];       /* V, filt: the filter that is an engine, and how loud; oct: how loud the octaves engine is */
    int   a, b, route; FxInst *inst; float instr[2]; float balance, depth, tone, plain;       /* -1 only A, 0 both, 1 only B; FL_, FR_; 0..1: how far; how bright the modulator; how much of A + B beside it */
    int   from, chords;                /* chords: two notes or more are heard as such; else one, always */
    float gate; int freeze;
    int   deaf;                        /* 1: nobody asks which notes are heard, so nobody listens for them */
    int   harmony, keep;               /* keep: the synth's waveform stays as it is */
    float arp; int order;              /* notes a second, one at a time; 0: together */
    float ease; int firm;              /* the ears: pn_track's */
    int   octaves;                     /* 1: it may play two notes an octave apart, as a harmonica with the tongue between them. Exactly so they repeat like one: for others that is what they are */
    float lo, hi;                      /* the instrument's lowest and highest note, Hz; 0: any */
    unsigned struck;                   /* for FX_PLAYED: the notes (bits) just begun */
    float wave;                        /* the slow wave, Hz */
    float ready, soft, sing, spit;     /* s sounds: how readily they are heard (0: not), how much softer they are for the engines, how much of them is noise in the vocoder, and how much goes with the synth and the instruments as it came: they have no note for it */
    float sens, up, down;              /* the envelope follower: 0..1; its slew each way, 0..1 (py_rise; fx_slow) */
    int   nplay; float play[PY_VOICES], vol[PY_VOICES];        /* the notes, for FX_PLAYED and FX_DRONE */
} FxParams;
typedef struct { PrOut r; float table[1025], hz[PN_VOICES], amp[PN_VOICES], form[2]; int two, noise; } FxNews;
typedef struct {
    Pr pr; PyWave wave; int noise;                                               /* the listening thread's */
    FxNews news[3]; int back, front; atomic_int mid;                  /* handed over without waiting */
    PrRender rr; Py py; Pv pv; Pg pg; Po po, deep; Pl pl; Wa wa; Pt pt; Pb pb; int seen, twos, chord, unsure, alone, twin, since; float even, single, both[2]; float gain, lv[4], mouth[2], beat, env, ea, eb, em, ed; int step, near[PY_VOICES]; unsigned rng;       /* the audio thread's */
    struct { int route; float open, e[2], m[2][2], d, amt, plain, line[2][2][512], back[2], iv[2], bal, oct, filt; unsigned at; Pv pv; } x;                                 /* the routing */
    Ph ph; float br; _Atomic float sib, mute;       /* s sounds: how much of what comes in; and no voice under them */
    atomic_int fed; float alt[8192];        /* fed: the resynthesis is made from the other engine; its sound, by the same count as the mic's. The listening is given it, FX_LATE behind, so that it is all there */
    float peak, low, was, hold, growl, said, slid; int quick, tongue; atomic_uint hits; _Atomic float hist[64], follow, top, hz, bright, loud, last, hollow, rough, slow; atomic_int many; _Atomic float note[PN_VOICES], vol[PN_VOICES]; atomic_uint at;          /* the fast note, every 256 samples; last: the last there was */
} Fx;
#define FX_LATE 512
int  fx_routed(int a, int b, int route);                              /* the route as it can be between these two */
int  fx_now(Fx *, int route);                                         /* the route as it is: a new one comes in once the last has faded. For each piece, before its engines */
void fx_join(Fx *, const FxParams *, int route, const float *you, float A[2][64], float B[2][64], float *l, float *r, int n);       /* n up to 64: what comes of the two; over l and r */
float fx_slow(float);                  /* 0..1 to seconds: at once, or 5 ms to 5 s */
void fx_init(Fx *);
int  fx_hiss(Fx *, const FxParams *, const float *in, float *top, int n);        /* the audio thread, n up to 64: listens for an s. 1: nothing else is there. fx_play does it by itself */
void fx_quiet(Fx *);                                                  /* the audio thread */
void fx_listen(Fx *, const FxParams *, const Pn *, unsigned at);      /* after each frame of pn_process; at: samples taken in until then, as counted by fx_play */
void fx_play(Fx *, const FxParams *, const float *in, float *L, float *R, float *const *feed /* [FX_FEEDS], or 0 */, int n);      /* n up to 4096; adds */
