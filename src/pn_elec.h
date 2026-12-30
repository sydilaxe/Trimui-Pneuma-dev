/* SPDX-License-Identifier: GPL-3.0-or-later */
/* pn_elec - electronic instruments for a controller with a breath and a bend for each note. Each note answers to its own breath, in how it
 * sounds more than in how loud it is; the notes leave each other alone, but for
 * rub: what two notes make between them in one warm valve. 48 kHz, stereo. One thread; no allocation, locks or files. */
#pragma once
#include "pn_dm48.h"
#define PX_VOICES 8
enum { PX_WIRE, PX_SWARM, PX_MAGNETS, PX_PULSAR, PX_RADIO, PX_OWN, PX_KINDS = PX_OWN + DM_KINDS };        /* after the first five, pn_dm48's */
typedef struct { const char *name, *what; struct { const char *name, *what; float at; } set[4]; float tail; } PxKind;       /* set: no name, no such setting */
extern const PxKind px_kind[PX_KINDS];
typedef struct { int on, fresh; float hz, breath, tone; } PxNote;                     /* fresh: a new note since the last time */
typedef struct { int kind; float p[4], tail, dirt, air, rub; } PxParams;          /* 0..1 */
#define PX_P 10
typedef struct { float line[1024], hp, cab[3], up[8], down[8], sat[2]; int w; } PxAmp;
typedef struct {
    struct { float e, e0, b, ph[PX_P], f[PX_P], r[PX_P], a[PX_P], lp[4], amp, gate, side; int n; } v[PX_VOICES]; DmVoice dm[PX_VOICES];
    PxAmp amp[PX_VOICES]; float cab[4], noise[4], rub, rl, rh, rb, rsat[2], rup[8], rdn[8]; int was; unsigned rng;
} Px;
void px_init(Px *);
float px_tail(float);                  /* 0..1 to seconds */
void px_process(Px *, const PxParams *, const PxNote *, float *L, float *R, int n);      /* n up to 16; adds. v[].e is then how loud each still is */
