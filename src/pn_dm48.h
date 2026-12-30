/* SPDX-License-Identifier: GPL-3.0-or-later */
/* pn_dm48 - eight engines of DM48 Engine, the Organelle patch for the Lekholm DM48X (github.com/sydilaxe/organelle-DM48xEngine-dev), rebuilt from their formulas.
 * One voice at a time. One thread; no allocation, locks or files. */
#pragma once
enum { DM_FERAL, DM_VOLT, DM_HALO, DM_UNDER, DM_VELVET, DM_LYRA, DM_DOOM, DM_FRASIL, DM_KINDS };
#define DM_LINE 4096
typedef struct { float ph[8], z[24], r[8], sh[4], es, a; int t; float past[128], line[DM_LINE]; int w, at; unsigned rng; } DmVoice;
void dm_start(DmVoice *, unsigned seed);
/* hz: the note, bent; e0, e1: the breath as it was and as it is now; tone 0..1, .5 as it is; p: the engine's four knobs; body: a tone an octave under. out is written over, n up to 16 */
void dm_play(int kind, DmVoice *, float hz, float e0, float e1, float tone, const float p[4], float body, float *out, int n);
