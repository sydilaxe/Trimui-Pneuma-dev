/* SPDX-License-Identifier: GPL-3.0-or-later */
/* pn_tape - a phrase of the sound itself, played round in its place: everything after it hears it as it hears the player. One thread, but for next. */
#pragma once
#include <stdatomic.h>
/* takes: counts the phrases there have been */
#define TP_LEN (48000 * 30)
enum { TP_LIVE, TP_RECORD, TP_PLAY };
typedef struct { atomic_uint takes; atomic_int go, stop, ready, state, len; int at; float buf[TP_LEN]; } Tape;
void tp_next(Tape *);                  /* any thread: live, record, play, live ... */
void tp_stop(Tape *);                  /* any thread: live */
/* another phrase in, and round it goes: call it until it says 1 (the audio thread has to let go of the last one first) */
int tp_load(Tape *, const float *x, int n);
void tp_run(Tape *, float *x, int n);  /* the audio thread: the sound in, recorded or replaced */
