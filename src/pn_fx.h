/* SPDX-License-Identifier: GPL-3.0-or-later */
/* pn_fx - the synthesis effect: a sound, and up to four things made of it, mixed. What is heard is made in the audio thread from the sound as it
 * comes in; a second thread listens more closely, a moment behind, and only steers. No allocation, locks or files. */
#pragma once
#include "pn_bank.h"
#include "pn_grain.h"
#include "pn_resyn.h"
#include "pn_synth.h"
#include "pn_track.h"
#include "pn_voc.h"
#include <stdatomic.h>
#include <stdint.h>
enum { FX_HEARD, FX_PLAYED, FX_DRONE };                               /* where the notes come from */
enum { FH_NONE, FH_THIRD, FH_FIFTH, FH_TRIAD, FH_SIXTH, FH_OCTAVE, FH_KINDS };       /* notes added in the key, over each note; the sixth and the octave under it */
enum { FA_UP, FA_DOWN, FA_BOTH, FA_ANY, FA_KINDS };
extern const char *const fx_harmonies[FH_KINDS], *const fx_arps[FA_KINDS];
enum { FX_RESYN, FX_SYNTH, FX_VOC, FX_OWN, FX_FEEDS };               /* mono feeds beside the mix */
typedef struct {
    float own, resyn, synth, voc;      /* how much of each; the texture's is G.amount */
    PrParams R; PyParams Y; PgParams G;
    int   from, chords;                /* chords: two notes or more are heard as such; else one, always */
    float gate; int freeze;
    int   deaf;                        /* 1: nobody asks which notes are heard, so nobody listens for them */
    int   harmony, keep;               /* keep: the synth's waveform stays as it is */
    float arp; int order;              /* notes a second, one at a time; 0: together */
    float lo, hi;                      /* the instrument's lowest and highest note, Hz; 0: any */
    unsigned struck;                   /* for FX_PLAYED: the notes (bits) just begun */
    float wave;                        /* the slow wave, Hz */
    float sens, up, down;              /* the envelope follower: 0..1; its slew each way, 0..1 (py_rise; fx_slow) */
    int   nplay; float play[PY_VOICES], vol[PY_VOICES];        /* the notes, for FX_PLAYED and FX_DRONE */
} FxParams;
typedef struct { PrOut r; float table[1025], hz[PN_VOICES], amp[PN_VOICES], form[2]; int two, noise; } FxNews;
typedef struct {
    Pr pr; PyWave wave; int noise;                                               /* the listening thread's */
    FxNews news[3]; int back, front; atomic_int mid;                  /* handed over without waiting */
    PrRender rr; Py py; Pv pv; Pg pg; Pt pt; Pb pb; int seen, twos, chord, unsure, alone; float gain, lv[4], mouth[2], beat, env, ea, eb, em, ed; int step, near[PY_VOICES]; unsigned rng;       /* the audio thread's */
    float peak, low, was, hold, growl, said, slid; int quick, tongue; atomic_uint hits; _Atomic float hist[64], follow, top, hz, bright, loud, last, hollow, rough, slow; atomic_int many; _Atomic float note[PN_VOICES], vol[PN_VOICES]; atomic_uint at;          /* the fast note, every 256 samples; last: the last there was */
} Fx;
float fx_slow(float);                  /* 0..1 to seconds: at once, or 5 ms to 5 s */
void fx_init(Fx *);
void fx_quiet(Fx *);                                                  /* the audio thread */
void fx_listen(Fx *, const FxParams *, const Pn *, unsigned at);      /* after each frame of pn_process; at: samples taken in until then, as counted by fx_play */
void fx_play(Fx *, const FxParams *, const float *in, float *L, float *R, float *const *feed /* [FX_FEEDS], or 0 */, int n);      /* n up to 4096; adds */
