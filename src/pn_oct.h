/* SPDX-License-Identifier: GPL-3.0-or-later */
/* pn_oct - one, two and three octaves under a sound, chords and all, without finding its notes first: the sound is split into narrow bands, and each
 * partial's own turning is halved. So it follows at once, and there is no note to get wrong. And two voices of it moved
 * by any interval, up or down, in the same way. */
#pragma once
#define PO_BANDS 120
typedef struct {
    float re[2][PO_BANDS], im[2][PO_BANDS], wr[PO_BANDS], wi[PO_BANDS], g[PO_BANDS], eq[PO_BANDS], a[PO_BANDS], h[64], up[3][32], lp[3][2], lev[3], sl[2], st[2], top[2][2]; int w, k, uw, look, n;
    int peak[PO_BANDS], of[PO_BANDS]; float hr[3][PO_BANDS], hi[3][PO_BANDS], pr[PO_BANDS], pi[PO_BANDS], turn[2][PO_BANDS], inc[PO_BANDS], amp[PO_BANDS], amp0[PO_BANDS], mix[4];       /* the partials: a peak and the bands that go with it; and where each octave's turning is, by its peak's band */
} Po;
void po_init(Po *);
typedef struct { float under[3], tone, shift[2], level[2], glide; } PoParams;       /* how loud each octave under is; tone 0..1; the two voices, semitones, and how loud; glide, seconds to get nearly there */
void po_process(Po *, const PoParams *, const float *in, float *out, int n);      /* adds to out */
