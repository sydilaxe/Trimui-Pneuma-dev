/* SPDX-License-Identifier: GPL-3.0-or-later */
/* pn_bank - notes and chords from a bank of filters a semitone apart: narrow where notes are low, wide and quick where they are high, and the pitch
 * read from each one's phase. Much sooner than a transform with one window for all. */
#pragma once
#define PB_BANDS 78                    /* C2 to F8 */
#define PB_VOICES 4
typedef struct {
    float re[3][PB_BANDS], im[3][PB_BANDS], wr[PB_BANDS], wi[PB_BANDS], g[PB_BANDS], fc[PB_BANDS], cr[PB_BANDS], ci[PB_BANDS], lr[PB_BANDS], li[PB_BANDS], h[64], e2; int w, k, look;
    float hz[PB_VOICES], amp[PB_VOICES]; int age[PB_VOICES], miss[PB_VOICES], n;      /* the notes it hears: a slot each while it lasts */
    float nf[PB_VOICES], na[PB_VOICES]; int on[PB_VOICES]; float pf[PB_BANDS], pa[PB_BANDS]; int np, looks; float pure, lo, hi, ease; int firm;      /* (lo, hi: as pn_track's) the partials of the last look, and how much of the sound under 5 kHz they are: near 1 for notes, little for noise */
} Pb;
void pb_init(Pb *);
void pb_process(Pb *, const float *in, int n, float level, float gate);
float pb_explains(const Pb *, float hz, float *better);        /* how much of what sounds (0..1) belongs to this one note; and the note as all its partials have it */
float pb_twin(const Pb *, float hz);                           /* over .8 or so, for a while: the note an octave higher sounds too */
