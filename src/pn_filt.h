/* SPDX-License-Identifier: GPL-3.0-or-later */
/* pn_filt - a filter for any engine, or the mic alone, to go through: nine models, in stereo, with a drive, an envelope and an envelope follower of its own.
 * No allocation, locks or files. The CEM is pn_poles.h; the others are written from how each circuit is laid out (its poles, what it feeds back and where that
 * clips), not measured against one. */
#pragma once
enum { PL_CEM, PL_MOOG, PL_SEM, PL_SERGE, PL_LOWER, PL_STEINER, PL_MS, PL_DIODE, PL_MFOS, PL_N };
enum { PS_LOW, PS_LOW2, PS_BAND, PS_HIGH2, PS_HIGH, PS_NOTCH, PS_PHASE, PS_N };       /* low and high are 24 dB an octave where there are four poles; the 2s are 12 */
enum { PV_SOFT, PV_PREAMP, PV_N };       /* the drive: a rounded top, or a preamp of two transistors, one after the other */
extern const char *const pl_drives[PV_N], *const pl_models[PL_N], *const pl_shapes[PS_N];
typedef struct {
    int model, shape;                  /* PL_, PS_; a shape the model hasn't got: its nearest */
    float cut, res, drive;             /* 0..1; the drive at 0 isn't there */
    int kind, after;                   /* PV_; the drive after the filter, not before it */
    float tone, level;                 /* the drive's: 0..1; dB */
    float track, env, follow;          /* how far the note (0..1, at 1 all the way), the envelope and the loudness (-1..1) move it */
    float up, down;                    /* the follower's slews, 0..1: py_rise, pl_fall */
    float attack, decay, sustain, release;       /* 0..1: py_rise, py_fall */
} PlParams;
typedef struct { struct { float z[4], q, up[8], down[8], px[2][2], cap[4]; } c[2]; float env, fol, peak, ref, hz, at, dr, tn, vl, rs, fade, was[8]; int stage, on, model, shape, kind, after; } Pl;
int pl_shape(int model, int shape);    /* what that model has nearest to it */
float pl_fall(float);                  /* 0..1 to seconds: at once, or 5 ms to 5 s */
float pl_hz(int model, float cut);     /* where it stands, Hz */
void pl_init(Pl *);
/* over l and r, n up to 4096. key: what the follower listens to, or NULL and level, 0..1; hz: the note, 0: none; on: something is playing; hit: a note has just begun */
void pl_process(Pl *, const PlParams *, const float *key, float level, float hz, int on, int hit, float *l, float *r, int n);
