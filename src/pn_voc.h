/* SPDX-License-Identifier: GPL-3.0-or-later */
/* pn_voc - a channel vocoder, 24 bands: the sound's spectrum on the synthesizer's oscillators, with no window to wait for. */
#pragma once
#define PV_BANDS 24
typedef struct { float m[4][PV_BANDS], c[4][PV_BANDS], e[PV_BANDS], g[PV_BANDS], a[PV_BANDS], k[PV_BANDS], cg[PV_BANDS], ca[PV_BANDS], form, nz; unsigned rng; } Pv;
void pv_init(Pv *);
void pv_process(Pv *, const float *sound, const float *carrier, float formant, float noise, float *out, int n);       /* formant: semitones; noise 0..1: how much of the carrier is noise instead, for an s. out is written over */
