/* SPDX-License-Identifier: GPL-3.0-or-later */
/* pn_hiss - s, sh, z and their like, within a few milliseconds: how much of the sound is over 4 kHz, and whether a voice is under it. No allocation, locks or files. */
#pragma once
typedef struct { float hum, lo[2], hi[2], el, eh, ea, share, over, usual, s, u, was; int held, new_; float ring[1024]; unsigned w; } Ph;
/* n up to 64. note: Hz, 0 none: then what repeats with it is not hiss, however high; ready: 0 (off) .. 1; gate as pn_split's. top, n samples or NULL: what was over the line.
 * Then s: 0..1, how much of it is an s; u: 0..1, that there is no voice under it, gliding; held: how long that has been so, in samples */
void ph_process(Ph *, const float *in, int n, float note, float ready, float gate, float *top);
