/* SPDX-License-Identifier: GPL-3.0-or-later */
/* pn_grain - a texture made of the sound just heard: overlapping grains from the last few seconds, near or far back, at its own pitch or moved. */
#pragma once
#define PG_LEN 262144                  /* 5.5 s at 48 kHz */
#define PG_GRAINS 24
enum { PG_SAME, PG_DOWN, PG_FIFTH, PG_UP, PG_STACK, PG_PITCHES };     /* as heard; an octave down; a fifth up; an octave up; all of them */
typedef struct { float amount, size, reach; int pitch, hold; } PgParams;      /* 0..1; grains of 30 to 500 ms; from now to 5 s back; hold: nothing new is taken in */
typedef struct { float buf[PG_LEN]; unsigned w, rng; int have;       /* have: how much of it has been filled since it was cleared */ float next, amt; struct { int on, n, at; double pos; float rate, l, r; } g[PG_GRAINS]; } Pg;
void pg_init(Pg *);
void pg_clear(Pg *);
void pg_process(Pg *, const PgParams *, const float *in, float *L, float *R, int n);      /* adds to what is there */
