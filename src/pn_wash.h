/* SPDX-License-Identifier: GPL-3.0-or-later */
/* pn_wash - five things made of a sound, one sound in, stereo out: each note held on and dying away; strings that ring along; time slowed to a wash; the last
 * long note kept as a drone; and the sound cut up in time with the beat. No note has to be known: where one is, the held ones are only smoother. */
#pragma once
enum { WA_SUSTAIN, WA_STRINGS, WA_SMEAR, WA_DRONE, WA_SHRED, WA_KINDS };
enum { WT_KEY, WT_ALL, WT_FIFTHS, WT_HEARD, WT_KINDS };      /* what the strings are tuned to: the scale; every semitone; the key's root and fifth; the notes last heard */
typedef struct {
    float length;      /* sustain, strings, smear: seconds until it is 60 dB down */
    float bloom;       /* sustain: seconds until a note is all there. drone: to go from one to the next */
    float dark;        /* 0..1: how much of the top goes as it dies; strings, drone: how much is gone from the start */
    float octave;      /* sustain, drone: -1..1: the same an octave under or over, beside it */
    float wide;        /* 0..1 */
    float slow, blur;  /* smear: how many times slower; 0..1 */
    int   tuned, low, scale, key; float buzz;      /* strings: WT_; the octave they begin at; and 0..1 */
    float catch_, sway;        /* drone: how long a note has to be held, seconds; 0..1: how much it moves by itself */
    double pos, inc; float chance, back, again, jump, gate;      /* shred: where in the beat, in steps, and how much a sample; 0..1: how many steps are cut, how often one goes backwards, is repeated, leaps an octave; how much of each is heard */
    int   light;       /* 0; 1, 2: there is little time: fewer at once. What sounds already isn't cut off, only let go sooner */
} WaParams;
#define WA_LAYERS 10                   /* eight that sound, and two for those on their way out */
#define WA_SEG 24000
#define WA_HEADS 7
#define WA_GRAINS 6
#define WA_STRINGS_N 24
typedef struct { int on, n, at; double start; float pan; } WaGrain;
typedef struct { int on, rec, len, dying, held, born; float env, hz, lp[2][2], pan, turn; long age; WaGrain g[4]; float buf[WA_SEG]; } WaLayer;
typedef struct { WaLayer l[WA_LAYERS]; float fast, slow, peak, was; int since, apart, cur; unsigned rng; } WaSustain;
typedef struct { float d[WA_STRINGS_N][1024], ap[WA_STRINGS_N], z[WA_STRINGS_N], dc[WA_STRINGS_N], hz[WA_STRINGS_N], hp, last[WA_STRINGS_N]; int at, next; } WaStrings;
#define WA_RING (1 << 21)              /* 43 s */
typedef struct { float ring[WA_RING]; unsigned w; int have; struct { int on, dying; double pos; float env; long age; unsigned from; float lp[2][2]; WaGrain g[WA_GRAINS]; } h[WA_HEADS]; float fast, slow, ap[2][4][2600]; int apw, since; unsigned rng; } WaSmear;
typedef struct { float ring[32768]; unsigned w; WaLayer l[2]; int cur, steady, taken; float x, hz, env, lfo[2]; unsigned rng; } WaDrone;
#define WA_CUTS (1 << 20)              /* 21 s */
typedef struct { int kind, len, at, gate; float rate; unsigned from; } WaCut;       /* kind 0: as it comes in */
typedef struct { float ring[WA_CUTS]; unsigned w; int have; long long step; WaCut c[2]; float mix; int first; unsigned rng; float side; } WaShred;
typedef struct { WaSustain sus; WaStrings str; WaSmear sm; WaDrone dr; WaShred sh; float level[WA_KINDS]; } Wa;
void wa_init(Wa *);
void wa_clear(Wa *, int kind);
/* in: n samples, up to 64; note: Hz, or 0; hit: something was struck; hold: nothing new is taken in, and nothing dies. level is reached within a piece. Adds to l and r */
void wa_process(Wa *, int kind, const WaParams *, float level, const float *in, float note, int hit, int hold, float *l, float *r, int n);
