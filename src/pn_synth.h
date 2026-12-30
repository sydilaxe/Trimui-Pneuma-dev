/* SPDX-License-Identifier: GPL-3.0-or-later */
/* pn_synth - a synthesizer played by a sound: its notes are the oscillators' notes, its loudness the amplifier, its loudness and brightness the
 * filter. The sound itself can be the oscillators
 * too: its own harmonics as a waveform, or the sound as FM or ring modulation. No allocation, locks or files. */
#pragma once
#include "pn_split.h"
enum { PF_LOW, PF_SOFTLOW, PF_BAND, PF_WIDE, PF_SOFTHIGH, PF_HIGH, PF_NOTCH, PF_PHASE, PF_MOUTH, PF_KINDS };      /* Quartet's eight; or the shape of the player's mouth */
enum { PD_WARM, PD_FOLD, PD_CRUSH, PD_KINDS };
extern const char *const py_filters[PF_KINDS], *const py_dirts[PD_KINDS];
#define PY_HARM 32
#define PY_VOICES 6
enum { PY_SOURCE, PY_THRU, PY_SAW, PY_SQUARE, PY_PULSE, PY_WIDE, PY_FM, PY_SOUNDFM, PY_RING, PY_NOISE, PY_WEST, PY_WAVES };
extern const char *const py_waves[PY_WAVES];
typedef struct {
    int   wave, octave;                /* octave -2..2 */
    float shape;                       /* 0..1: folding, detune, width or depth, as the wave has it */
    float cutoff, res;                 /* 0..1 */
    float loud, bright;                /* 0..1: how far the sound's loudness and brightness open the filter */
    float attack, release;             /* 0..1: 3 ms to 1 s, 10 ms to 5 s */
    float glide;                       /* portamento, 0..1 (py_slide). 0 and no legato: each new note is a new voice, and the last one rings out; else one voice goes from note to note */
    int   legato, onlyslur;            /* legato: a slurred note doesn't start again, only its pitch changes; onlyslur: portamento between slurred notes, not to one that was tongued */
    int   hit;                         /* the notes (bits) that are being struck now, whether their pitch changes or not */
    int   voices;                      /* 1..PY_VOICES */
    int   wave2; float step2, mix2;    /* a second oscillator: its waveform, how many semitones from the first, 0..1 how much of it */
    int   filter;                      /* PF_ */
    float mouth[2], q;                 /* the player's two formants, Hz, for PF_MOUTH */
    int   dirt; float drive;           /* PD_; 0..1 */
    /* west coast, after Quartet. PY_WEST: sine, triangle, square, saw and the sound's own, one into the next, phase-modulated by a sine that can bend itself */
    float morph, fm, ratio, feedback;  /* morph 0..1; ratio of the modulator to the note */
    float fold, symmetry;              /* 0..1: any waveform through a folder, sin(k x + s) */
    float gate;                        /* 0..1: quieter is duller too, as in a low-pass gate */
    float env, attack2, decay, sustain, release2;       /* the filter's envelope: how far, -1..1; its times (py_rise, py_fall); 0..1 */
    float open, follow;                /* the envelope follower opens the filter, -1..1; where it is, 0..1 */
} PyParams;
typedef struct { struct { float f, to, a, ph[5], ph2[5], lfo, z[4], q, fe, of; int stage, quick; float up[8], down[8], x0[2], px[2]; struct { float pm, m1, m2; } w[2]; int slot; } v[PY_VOICES]; int of[PY_VOICES], next, loud, since; float fo, lev, br, kept[PY_VOICES]; int every[PY_VOICES]; float tap[5], comp; unsigned rng; float tab[2][1025]; int now, fade; } Py;
typedef struct { float harm[PY_HARM]; } PyWave;
float py_slide(float);                 /* 0..1 to seconds, to get nearly there: 20 ms to 2 s */
float py_rise(float), py_fall(float);      /* 0..1 to seconds: at once, or 1 ms to 2 s; 10 ms to 3 s */
void py_init(Py *);
void py_wave(PyWave *, const Pn *, float hz, float top, float *table /* [1025] */, int keep);       /* by the thread that listens: the waveform of what is heard now. top: the highest note to play it at; keep: the one it has is kept, whatever is heard */
void py_newtable(Py *, const float *table);
/* the notes (Hz, 0: none) and how much of the sound's loudness each has. mono; raw: the oscillators at an even level, for the vocoder. Both are written over */
void py_process(Py *, const PyParams *, const float *hz, const float *vol, int notes, float rms, float bright, const float *sound, float *out, float *raw, int n);
