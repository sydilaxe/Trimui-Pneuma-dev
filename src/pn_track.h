/* SPDX-License-Identifier: GPL-3.0-or-later */
/* pn_track - one note's pitch, as soon as it can be known: from the last two and a half periods, looked at every 2.7 ms. Also how loud and bright, now. */
#pragma once
typedef struct { float h[64], b[1024]; int k, at; unsigned w; float hum, hz, cand, env2, hp2, hpz, rms, bright, sure; float high, top; int over, seen, miss, held, lost; float hint, flick, out; float base, lo, hi; int solo, fresh; float ease; int firm; } Pt;       /* ease: 0 the usual; how unclear a sound may be and still have a note, 1 as usual. firm: how much longer a new note has to last, -1 to 3 */      /* base: the last note that settled; solo: only ever one note; fresh: looks since a note was struck, counted down */      /* lo, hi: no note is outside these, Hz; 0: it could be any */
void pt_start(Pt *);
void pt_track(Pt *, const float *in, int n, float gate);      /* then out (Hz, 0: no note), rms, bright (0..1). hint, if there is one: the note a slower and surer ear hears, asked when this one can't decide, as when the last note still rings in the room */
