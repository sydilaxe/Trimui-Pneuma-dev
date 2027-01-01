/* SPDX-License-Identifier: GPL-3.0-or-later */
/* pn_flex - a phrase with its speed, pitch and formants each by itself, live. It is listened to first, with the ears the mic has: where there is one
 * note, and which; where more; where an s. One note is made of its periods, which keeps a voice or a reed itself; more are made of 32 bands that each
 * go their own way; an s, and breath, stay as they are. From one to the other it goes as the phrase does. */
#pragma once
#include "pn_flexv.h"
#include <stdatomic.h>
enum { FX_FINE, FX_GRAINY };
typedef struct { float time, pitch, formant; int kind; double beats, beat, bpm; int follows; unsigned no; } FlexSet;       /* 1, 0, 0: as it was. beats: how long the phrase is to be, 0: as it is; beat: where the clock is, if follows. no: which phrase the tape has; another one is not played */
typedef struct {                       /* a phrase, and what is known of it: the rough way at once, the others as they are ready */
    int n, kind, near_; float *x; VpEar *ear; VpSample *_Atomic lite, *_Atomic solo, *_Atomic bands; atomic_int stage, drop, done; float one; int alone; unsigned no;       /* stage: 1 rough, 2 listened to, 3 all. one: how much of it is single notes. alone: for tests, nothing but the solo player */
} FlexTake;
FlexTake *flex_new(const float *x, int n, int kind);      /* a copy; x at 48 kHz */
void flex_make(FlexTake *);                               /* all of it: seconds, on a thread of its own. Gives up soon when drop is set */
void flex_free(FlexTake *);
typedef struct {
    FlexTake *_Atomic next, *_Atomic gone; FlexTake *take;        /* next: to the audio thread; gone: back from it, to be freed */
    VpVoice v[2], solo; int at_v, on, singing, lost; float fade, wet, mix; const VpSample *of[2]; double at, from_beat; unsigned rng; float drift, drift_to; int drift_n, have, handed; float out[64];
} Flex;
int flex_plain(const FlexSet *);                          /* nothing asked of it: the tape itself will do */
/* the audio thread. x: the tape as it plays, n up to 4096, which this takes the place of when there is something to do. *head: where the tape is; it is moved to where this was when it hands back. playing 0: nothing */
void flex_run(Flex *, const FlexSet *, float *x, int n, int playing, int *head);
