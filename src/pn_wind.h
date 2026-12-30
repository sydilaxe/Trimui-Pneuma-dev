/* SPDX-License-Identifier: GPL-3.0-or-later */
/* pn_wind - wind instruments that breathe: physical models played by breath, from MIDI or from what pn_split hears.
 * 48 kHz, stereo out, 8 voices. One thread; no allocation, locks or files. */
#pragma once
#include "pn_elec.h"
#include "pn_mpe.h"
#include "pn_synth.h"
#include <stdint.h>
#define PW_VOICES 8
#define PW_DELAY 2048
enum { PW_REED, PW_SAX, PW_FLUTE, PW_FREE, PW_MODELS, PW_SYNTH = PW_MODELS + PX_KINDS, PW_SOLO, PW_ALL };     /* after these, pn_elec's; then pn_synth, many notes or one. cylinder and reed; cone and reed; jet; free reed (harmonica, sheng) */
const char *pw_name(int model);
typedef struct {
    int model;
    float bright;     /* 0..1 */
    float air;        /* breath noise, 0..1 */
    float growl;      /* 0..1: sung into the horn */
    float vibrato;    /* 0..1, as breath vibrato; the mod wheel adds to it */
    float space;      /* 0..1 */
    float bend_range; /* semitones, for a channel outside MPE that hasn't said */
    int mpe;          /* PZ_AUTO, PZ_ON, PZ_OFF, PZ_EACH */
    int mono;         /* one note at a time, slurred: for a wind controller. MPE is played in full whatever this says, and so are channels 2-16 with PZ_EACH */
    float level;
    float glide; int onlyslur;         /* portamento, seconds to get nearly there, for mono; onlyslur: only between notes that overlap */
    float own[4], tail, rub;         /* pn_elec's */
    float tune[12];   /* semitones, for C, C#, ... B */
    PyParams synth; const float *in;   /* for PW_SYNTH and PW_SOLO; in: a sound for the waveforms made of one, or 0 */
    const float *hz, *vol; int notes; float loud, tilt; unsigned hit;        /* hz: not 0: these notes (0: none), not MIDI's, each with its part of a loudness (as rms) and how bright; hit: those struck now */
} PwParams;
typedef struct { int on, note, ch, rel, quick, fresh; float hz, ext, off_bend, d1[PW_DELAY], d2[PW_DELAY], z1, z2, dcx, dcy, ph, gph, p, last, env; int w; } PwVoice;
typedef struct {
    PwVoice v[PW_VOICES]; PnZone z; float bend[16], breath[16], tone[16], mod, porta; int src[16]; float vel[16], key[16][128];
    unsigned rng; float vib; Px px; float fdn[4][4096], fl[4]; int fp; int next, used, wet; Py py; unsigned struck; float heard[3];       /* the loudest breath now, its brightness, its note */
} PwSynth;
void pw_init(PwSynth *);
void pw_defaults(PwParams *);
void pw_midi(PwSynth *, const PwParams *, const uint8_t *msg, int n);
void pw_off(PwSynth *);
void pw_process(PwSynth *, const PwParams *, float *L, float *R, int n);     /* adds to what is there */
