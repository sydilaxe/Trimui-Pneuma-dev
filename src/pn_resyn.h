/* SPDX-License-Identifier: GPL-3.0-or-later */
/* pn_resyn - the sound made again from what it is made of: up to 48 partials and 16 bands of breath a frame (10.7 ms). In between, anything
 * can be done to it: time, pitch and formants each on their own, partials spread, smeared or pulled to a key, or harmonics
 * added. Live, or a recorded phrase; by itself, or played by up to four notes. No allocation, locks or files. */
#pragma once
#include "pn_split.h"
#define PR_VOICES 4
#define PR_OSC 72
#define PR_FRAMES 1875                 /* 20 s of phrase */
enum { PR_LIVE, PR_RECORD, PR_PHRASE };
typedef struct {
    float pitch, formant;              /* semitones, one without the other */
    float speed;                       /* of a phrase: 1 as played, 0 standing still, -1 backwards */
    float spread;                      /* -1..1: the partials closer together or further apart than a harmonic series */
    float blur;                        /* 0..1: how slowly each partial follows */
    float detail;                      /* 0..1: how many partials, the strongest first */
    float breath;                      /* 0..2 */
    float harm, sub[3];                /* 0..1: harmonics added over each note heard; and one, two and three octaves under it all: pn_oct makes them, not this */
    float pull; int scale, key; float tune[12];        /* 0..1: each partial towards the nearest note in the key, as tuned */
    int   freeze, hiss;                /* hiss: an s, with no note in it */
    int   nplay; float play[PR_VOICES], vol[PR_VOICES];        /* -1: by itself. Else the notes that play it, Hz, and how loud */
} PrParams;
typedef struct { int n; float f[PN_PARTIALS], a[PN_PARTIALS], noise[PN_NBANDS], hz[PN_VOICES], amp[PN_VOICES], f0, rms; } PrFrame;
/* what is to sound, from the thread that listens to the thread that plays */
typedef struct { float f[PR_VOICES][PR_OSC], a[PR_VOICES][PR_OSC]; unsigned char gen[PR_VOICES][PR_OSC]; float noise[PN_NBANDS], rms, follow, f0; int held; } PrOut;       /* f0: the note these belong to, if they are to move with it */
typedef struct {
    PrFrame live, now, fr[PR_FRAMES]; int state, len; double pos; float root, ng[PN_NBANDS];
    struct { struct { float src, f, a, ta, tf; unsigned char gen; } o[PR_OSC]; } v[PR_VOICES];
} Pr;
typedef struct { float f[PR_VOICES][PR_OSC], a[PR_VOICES][PR_OSC], ph[PR_VOICES][PR_OSC]; unsigned char gen[PR_VOICES][PR_OSC]; float ng[PN_NBANDS], nz[PN_NBANDS][2], bg[PN_NBANDS], ba[PN_NBANDS], bm[PN_NBANDS], g, f0, scale; int left; unsigned rng; } PrRender;
void pr_init(Pr *);
void pr_quiet(Pr *);                   /* silence now; the phrase is kept */
int  pr_next(Pr *);                    /* live, record, phrase, live ...: the state it is now in */
float pr_seconds(const Pr *);          /* of phrase */
void pr_analyse(Pr *, const PrParams *, const Pn *, float hz, float hz_now, PrOut *);          /* after each frame of pn_process. hz: the one note, as pn_track had it then (0: none); -1: use the notes pn heard. hz_now: as it is by now */
void prr_init(PrRender *);
void prr_new(PrRender *, const PrOut *);                               /* a new one has come */
void prr_render(PrRender *, const PrOut *, float rms, float hz, float *L, float *R, int n);      /* how loud the sound is now, and its note. Added */
