/* SPDX-License-Identifier: GPL-3.0-or-later */
/* pn_grain - a texture made of the sound just heard: grains from the last few seconds, near or far back, from a few apart to a dense wash, at their own pitch or moved. */
#pragma once
#define PG_BITS 19
#define PG_LEN (1 << PG_BITS)          /* 10.9 s at 48 kHz */
#define PG_HALVES 4                    /* the same again at a half, a quarter and an eighth of the rate, for grains played faster: nothing folds back */
#define PG_GRAINS 160
#define PG_SUBS 3
enum { PG_SAME, PG_DOWN, PG_FIFTH, PG_UP, PG_STACK, PG_PITCHES };     /* as heard; an octave down; a fifth up; an octave up; all of them */
typedef struct {
    float amount, size, reach;         /* 0..1. size: pg_seconds; reach: from now to 5 s back */
    int pitch, hold;                   /* hold: nothing new is taken in */
    float dense, wide, fade;           /* 0..1: how many at once (pg_overlap); from the middle to all across; how much of a grain is its fades (pg_fade), 0 none: a hard edge */
    float semis, scatter; int octaves; /* moved by so many semitones; each a little off, up to an octave; each up to so many octaves away, either way */
    int sync, tick;                    /* in time: grains start together where tick says, samples from now (-1: not in this piece), more of them the denser it is */
    float sub[PG_SUBS];                /* with each grain, how loud another one, two and three octaves under it */
} PgParams;
typedef struct { float buf[PG_LEN * 2]; unsigned w, rng; int have;       /* have: how much of it has been filled since it was cleared */ float next, amt, hb[6]; struct { int on, n, at, lv; double pos; float rate, l, r, edge; } g[PG_GRAINS]; } Pg;
float pg_seconds(float size);          /* 4 ms to 4 s */
float pg_overlap(float dense);         /* one in ten, to 32 */
float pg_fade(float fade);             /* the part of a half grain each fade takes: 0 to 1 */
void pg_init(Pg *);
void pg_clear(Pg *);
void pg_process(Pg *, const PgParams *, const float *in, float *L, float *R, int n);      /* n up to 4096; adds to what is there */
