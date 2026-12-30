/* SPDX-License-Identifier: GPL-3.0-or-later */
/* pn_wav - a phrase to a file and back: mono, 48 kHz, 24 bits. It reads others too: 16, 24, 32 bits or float, any rate, any channels (mixed). */
#pragma once
int wav_write(const char *path, const float *x, int n);                /* 1: written whole */
float *wav_read(const char *path, int most, int *n);                   /* malloc'd, at 48 kHz, no more than most; NULL: not one */
