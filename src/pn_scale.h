/* SPDX-License-Identifier: GPL-3.0-or-later */
/* pn_scale - the key: which notes are in it (others go to the nearest that is), and how each of its twelve is tuned. */
#pragma once
#include <stdint.h>
#define PS_SCALES 27                   /* 0: all twelve notes */
const char *ps_name(int scale);
int ps_snap(int scale, int key, int note);      /* the nearest note in the key; the lower of two as near */
/* the same for a stream of MIDI, so that what was begun is ended whatever has been chosen since */
typedef struct { uint8_t to[16][128], n[16][128]; } PsHeld;     /* the note each held one became, + 1; how many became this one */
int ps_midi(PsHeld *, int scale, int key, uint8_t *m, int n);   /* changes the note in m; 0: don't pass it on */

#define PT_MAX 112
int pt_load(const char *path);         /* adds the tunings in a file, "Name: twelve offsets in cents from the key" a line; how many */
int pt_count(void);                    /* 0: equal */
const char *pt_name(int tuning);
int pt_find(const char *name);         /* 0 if it isn't there */
void pt_get(int tuning, int key, float semis[12]);              /* for C, C#, ... B */
