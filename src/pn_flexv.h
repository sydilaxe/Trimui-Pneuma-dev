/* SPDX-License-Identifier: GPL-3.0-or-later */
/* pn_flexv - time, pitch and formants of a sample, each on its own and live: the two players pn_flex is made of. vp_encode looks at a sample once; it
 * takes a while and allocates, so not in the audio thread. vp_render plays it, and neither allocates, locks nor waits. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#define VP_MAX_BANDS 40
#define VP_GRAINS 32
#define VP_BLOCK 64         /* frames made at a time; changes of `set` count from the next ones on */
#define VP_LEVELS 6
#define VP_EAR 256          /* frames from one thing heard to the next */
enum { VP_PHRASE,           /* anything: split into bands, and each band repeats or leaves out cycles */
       VP_SOLO,             /* one note at a time: grains of one period. The best formants */
       VP_LITE };           /* no analysis: ready at once, and rougher */
typedef struct { float hz; uint8_t solo, hiss; } VpEar;    /* what was heard there: the note (0: none), how much is the solo player's (0 to 255), and whether it is an s */
typedef struct {
    uint8_t type, per_octave, grainy, threads;  /* bands in an octave, 1 to 4 (0: 4). grainy: an octave each, and hard joins. threads that may work on it at once */
    float lowest, attacks;                      /* Hz: all below is one band (0: 80). 0 to 1: how readily something counts as an attack; negative: 0.5 */
    volatile int *done;                         /* if not NULL: percent, while it works */
    const VpEar *ear; int near_;                /* if not NULL */
} VpEncode;
typedef struct VpSample VpSample;
VpSample *vp_encode(const float *pcm, int frames, int channels, int rate, const VpEncode *how);      /* NULL when it cannot */
void vp_free(VpSample *);
int vp_type(const VpSample *);
int vp_frames(const VpSample *);
int vp_bands(const VpSample *);
int vp_attacks(const VpSample *, const uint32_t **at);      /* where the attacks are, in frames */
float vp_note(const VpSample *);                            /* solo: the usual pitch in Hz, 0 if there is none */
typedef struct {
    float time;         /* 1: as recorded, 0.5: half as fast, 0: stands still, negative: the phrase runs backwards */
    float pitch;        /* semitones */
    float formant;      /* semitones: the character moves, and not the notes. 0: it stays where it is when pitch changes */
    float follow;       /* 0 to 1: how far formants go with the pitch, as on a tape. vp_start: 0 for solo, else 1 */
    float gain;
    uint8_t loop;       /* 1: from the end back to the start, and the other way. 2: back and forth. A voice that starts before the
                         * part (or after it, backwards) plays its way in first */
    float from, to;     /* the part that is looped, or played: 0 to 1 of the sample. to = 0: its end */
    float robot;        /* solo: Hz, the note that it is sung on instead of its own; pitch counts from there. 0: off */
    float rough;        /* 0 to 1. Phrase: shorter fades where a piece is repeated or left out; 1: none. Solo: grains out of place, hoarse */
    float strict;       /* 0 to 1, phrase: only pieces that repeat this well are used, so time runs less evenly */
    float smear;        /* seconds, phrase: the highest band is this much behind the lowest */
    float spread;       /* semitones, phrase: the bands are out of tune, the highest by this much */
    float band[VP_MAX_BANDS];   /* phrase: gain of each band less 1: 0 is as it is, -1 silent */
} VpSet;

typedef struct {
    VpSet set;
    /* private */
    const VpSample *s;
    double at, step, next;
    float level;
    int rate, playing, prime, have, dir, gone, ngrain, count;
    float buf[2][VP_BLOCK];
    float form[VP_MAX_BANDS], formed;
    int formed_at;
    unsigned seed;
    struct { double pos, old; float fade, step, rho, gain; int seg, lvl, attack, round; } b[VP_MAX_BANDS];
    struct { double pos, step; float phase, rise, gain; } g[VP_GRAINS];
    float up[VP_LEVELS][2][9];
    int quiet[VP_LEVELS];
} VpVoice;

void vp_start(VpVoice *, const VpSample *, int rate, double from);  /* rate: of the output. from: frames. Resets set */
void vp_seek(VpVoice *, double to);                                 /* frames */
int vp_render(VpVoice *, float *l, float *r, int n);                /* adds to l and r (r may be NULL). 0: it has ended */

