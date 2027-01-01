/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Pneuma on the Brick. Two areas: a wind controller plays the wind models; a mic drives a synthesis effect (pn_fx) and sends MIDI. The audio thread
 * makes the sound; a thread of its own listens closely, one 512-frame piece at a time, so its bursts of work never hold it up. ("Taken apart" is
 * made by that thread and so comes 64 ms late.) */
#define _GNU_SOURCE
#include <SDL2/SDL.h>
#include <dirent.h>
#include <math.h>
#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/klog.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "appupdate.h"
#include "awake.h"
#include "uapanel.h"
#include "update.h"
#include "brick_input.h"
#include "gfx.h"
#include "midi.h"
#include "namepop.h"
#include "perflog.h"
#include "pn_fx.h"
#include "pn_midi.h"
#include "pn_mpe.h"
#include "pn_nav.h"
#include "pn_scale.h"
#include "pn_tape.h"
#include "pn_flex.h"
#include "pn_wav.h"
#include "pn_wind.h"
#include "usbaudio.h"
#define W 640
#define H 480
enum { M_HORN, M_MIC, M_FX }; static const char *const modes[] = {"wind", "taken apart", "synthesis"};
enum { P_MODE, P_MODEL, P_BRIGHT, P_AIRN, P_GROWL, P_VIB, P_SPACE, P_BEND, P_SLUR, P_LEVEL, P_KEY, P_NOTES, P_TUNE, P_BODY, P_SPLIT, P_SOURCE, P_KIND, P_DRONE, P_HALL, P_GATE, P_DRY, P_MPE, P_OUT, P_PORT, P_STEPS, P_FEEDS,
    P_OWN, P_RESYN, P_SYNTH, P_VOC, P_TEX, P_FROM, P_CHORDS, P_RPITCH, P_RFORM, P_RHARM, P_RSUB, P_RSPREAD, P_RBLUR, P_RDETAIL, P_RBREATH, P_RPULL, P_RSPEED,
    P_YWAVE, P_YSHAPE, P_YOCT, P_YCUT, P_YRES, P_YLOUD, P_YBRIGHT, P_YATT, P_YREL, P_YGLIDE, P_YVOICES, P_TSIZE, P_TREACH, P_TPITCH, P_CC1, P_CC2, P_CC3, P_CC4, P_CC5, P_CC6,
    P_YWAVE2, P_YSTEP2, P_YMIX2, P_YFILT, P_YDIRT, P_YDRIVE, P_KEEP, P_HARMONY, P_ARP, P_ORDER, P_WAVE,
    P_MORPH, P_FM, P_RATIO, P_FEEDBACK, P_FOLD, P_SYM, P_GATED, P_FENV, P_FDECAY, P_SOUND, P_ENGINE, P_ENGINE2, P_EATT, P_ESUS, P_EREL, P_FOPEN, P_FSENS, P_FUP, P_FDOWN, P_LEGATO, P_ONLYSLUR, P_PLAYER, P_PHRASE, P_HGLIDE, P_HONLY, P_KEEPS, P_SAVED, P_H1, P_H2, P_H3, P_H4, P_HTAIL, P_HRUB,
    P_TDENS, P_TFADE, P_TWIDE, P_TSEMI, P_TOCT, P_TSCAT, P_TSUB1, P_TSUB2, P_TSUB3, P_RSUB2, P_RSUB3, P_ROUTE, P_XDEPTH, P_XTONE, P_XPLAIN, P_MODEL2, P_LEVEL2, P_BALANCE, P_CAL, P_TRIM, P_LOW, P_HIGH, P_STEADY, P_SENSE, P_MARKS, P_OCT, P_O1, P_O2, P_O3, P_OTONE, P_OS1, P_OL1, P_OS2, P_OL2, P_OGLIDE,
    P_LFO, P_LTO, P_LAMT, P_LSPEED, P_LSYNC, P_LSHAPE, P_LPHASE, P_TEMPO, P_TSYNC,
    P_FILT, P_KMODEL, P_KSHAPE, P_KCUT, P_KRES, P_KDRIVE, P_KTRACK, P_KFOL, P_KFUP, P_KFDOWN, P_KENV, P_KATT, P_KDEC, P_KSUS, P_KREL, P_VKIND, P_VAFTER, P_VTONE, P_VLEVEL, P_SREADY, P_SSOFT, P_SVOC, P_CC7, P_BSCALE, P_SSYN,
    P_WSUS, P_WSTR, P_WSME, P_WDRO, P_WCUT, P_ULEN, P_UBLOOM, P_UDARK, P_UOCT, P_UWIDE, P_GLEN, P_GDARK, P_GTUNE, P_GLOW, P_GBUZZ, P_GWIDE, P_MSLOW, P_MBLUR, P_MLEN, P_MDARK, P_MWIDE, P_NCATCH, P_NFADE, P_NDARK, P_NOCT, P_NSWAY, P_NWIDE, P_CSTEP, P_CMUCH, P_CBACK, P_CAGAIN, P_CJUMP, P_CGATE, P_CWIDE, P_ZTIME, P_ZPITCH, P_ZFORM, P_ZBEATS, P_ZKIND, P_N };      /* the first a window on one of the eight, the next six its settings */
#define P_MORE P_TDENS       /* from here on: the synthesis again */
_Static_assert(P_N < 256, "a ready-made sound has them as bytes");
/* the engines, one library for both areas: the mic's own first, then the instruments of pn_wind, each by its name */
enum { E_NONE, E_RESYN, E_VOC, E_POLY, E_MONO, E_GRAINS, E_OCT, E_INST, E_FILT = E_INST + PW_SYNTH, E_WASH, E_LAST = E_FILT + WA_KINDS }; static const char *const engines[] = {"none", "resynthesis", "vocoder", "polyphonic synth", "mono synth", "grains", "octaves"};
static const char *const washes[WA_KINDS] = {"sustainer", "ringing strings", "smear", "drone", "shredder"};
static const char *ename(int e) { return e >= E_WASH ? washes[e - E_WASH] : e == E_FILT ? "filter" : e >= E_INST ? pw_name(e - E_INST) : engines[e]; }
/* what the notes can be: a tracker that knows doesn't take an overtone, a rumble or a room for a note */
static const struct { const char *name; float lo, hi; int one; float per, dark, light; } player[] = {{"anything", 0, 0, 0, 0.7f, 0.1f, 3.1f}, {"harmonica", 120, 2400, 0, 0.95f, 2.4f, 4.6f}, {"flute, recorder", 190, 2400, 1, 0.7f, 1.2f, 3.2f}, {"clarinet", 140, 2100, 1, 0.7f, 1.3f, 2.7f}, {"saxophone", 70, 1700, 1, 0.7f, 1, 3.1f}, {"trumpet", 150, 1600, 1, 0.7f, 1.3f, 3.2f}, {"trombone, low brass", 70, 750, 1, 0.7f, 0.6f, 3}, {"a voice", 72, 1150, 1, 0.5f, -0.1f, 2.3f}, {"guitar", 78, 1350, 0, 0.7f, 0.4f, 3.1f}, {"one note, any", 0, 0, 1, 0.7f, 0.1f, 3.1f}, {"didgeridoo, low drones", 45, 700, 1, 1, -0.7f, 1.8f}};
#define PLAYERS 11
#define SAVED 999
#define SOUNDS 25
static const struct { const char *name; float lo, hi, step, def; } par[P_N] = {
    {"What plays", 0, 2, 1, 0}, {"Instrument", 0, PW_ALL - 1, 1, 0}, {"Brightness", 0, 1, .02f, .5f}, {"Breath noise", 0, 1, .02f, .25f}, {"Growl", 0, 1, .02f, 0}, {"Vibrato", 0, 1, .02f, .15f}, {"Space", 0, 1, .02f, .25f}, {"Bend range", 1, 48, 1, 2}, {"One note, slurred", 0, 1, 1, 1}, {"Instrument level", 0, 1, .02f, .8f}, {"Key", 0, 11, 1, 0}, {"Notes in the key", 0, PS_SCALES - 1, 1, 0}, {"Tuning", 0, PT_MAX - 1, 1, 0},
    {"Mic: body size", -1, 1, .05f, 0}, {"Mic: tone to breath", 0, 1, .02f, .5f}, {"Mic: own to replaced", 0, 1, .02f, 0}, {"Mic: replaced by", 0, 2, 1, 0}, {"Mic: drone note", 0, 60, 1, 0}, {"Mic: breath hall", 0, 1, .02f, .3f}, {"Mic: gate", 0, 1, .02f, .2f}, {"Mic: straight through", 0, 1, .02f, 0}, {"MPE coming in", 0, 3, 1, 0}, {"Send MIDI", 0, 3, 1, 0}, {"Send it to", 0, 16, 1, 0}, {"New note at each step", 0, 1, 1, 0}, {"Outputs 3-6 to pedals", 0, 1, 1, 1},
    {"Original sound", 0, 1, .02f, .5f}, {"Resynthesis", 0, 1, .02f, .7f}, {"Synth", 0, 1, .02f, .4f}, {"Vocoder", 0, 1, .02f, 0}, {"Grains", 0, 1, .02f, 0}, {"Notes from", 0, 2, 1, 0}, {"Chords too", 0, 1, 1, 1},
    {"Pitch", -24, 24, 1, 0}, {"Formants", -12, 12, 1, 0}, {"Added harmonics", 0, 1, .02f, 0}, {"Octave under", 0, 1, .02f, 0}, {"Spread partials", -1, 1, .05f, 0}, {"Blur", 0, 1, .02f, 0}, {"Detail", 0, 1, .02f, 1}, {"Breath", 0, 1, .02f, .5f}, {"Partials to the key", 0, 1, .02f, 0}, {"Phrase speed", -2, 2, .1f, 1},
    {"Waveform", 0, PY_WAVES - 1, 1, 0}, {"Shape", 0, 1, .02f, .2f}, {"Octave", -2, 2, 1, 0}, {"Filter", 0, 1, .02f, .6f}, {"Resonance", 0, 1, .02f, .2f}, {"Loudness opens it", 0, 1, .02f, .4f}, {"Brightness opens it", 0, 1, .02f, .3f}, {"Attack", 0, 1, .02f, 0}, {"Release", 0, 1, .02f, .25f}, {"Portamento", 0, 1, .02f, 0}, {"Voices", 1, PY_VOICES, 1, 6},
    {"Grain length", 0, 1, .02f, .5f}, {"Reach back", 0, 1, .02f, .3f}, {"Grain pitch", 0, PG_PITCHES - 1, 1, 0}, {"CC: loudness", -1, 119, 1, 11}, {"CC: breath noise", -1, 119, 1, 2}, {"CC: brightness", -1, 119, 1, 74}, {"CC: middle", -1, 119, 1, 71}, {"CC: 1st formant, jaw", -1, 119, 1, 16}, {"CC: 2nd formant, tongue", -1, 119, 1, 17},
    {"Second waveform", 0, PY_WAVES - 1, 1, PY_SQUARE}, {"Second, semitones away", -24, 24, 1, 0}, {"Second, how much", 0, 1, .02f, 0}, {"Filter kind", 0, PF_KINDS - 1, 1, 0}, {"Drive kind", 0, PD_KINDS - 1, 1, 0}, {"Drive", 0, 1, .02f, 0}, {"Keep its waveform", 0, 1, 1, 0}, {"Harmony", 0, FH_KINDS - 1, 1, 0}, {"One after another", 0, 16, .25f, 0}, {"In what order", 0, FA_KINDS - 1, 1, 0}, {"Slow wave", .02f, 8, .1f, .15f},
    {"Morph", 0, 1, .02f, 0}, {"FM", 0, 1, .02f, 0}, {"FM ratio", 0, 11, 1, 2}, {"FM feedback", 0, 1, .02f, 0}, {"Fold", 0, 1, .02f, 0}, {"Symmetry", 0, 1, .02f, 0}, {"Low-pass gate", 0, 1, .02f, 0}, {"Envelope opens filter", -1, 1, .05f, 0}, {"Envelope decay", 0, 1, .02f, .4f}, {"Sound", 0, SOUNDS - 1, 1, 0}, {"Engine", 1, E_LAST, 1, E_RESYN}, {"Second engine", 0, E_LAST, 1, E_NONE},
    {"Envelope attack", 0, 1, .02f, 0}, {"Envelope sustain", 0, 1, .02f, 0}, {"Envelope release", 0, 1, .02f, .4f}, {"Follower opens filter", -1, 1, .05f, 0}, {"Follower sensitivity", 0, 1, .02f, .5f}, {"Follower slew up", 0, 1, .02f, 0}, {"Follower slew down", 0, 1, .02f, .3f},
    {"Legato", 0, 1, 1, 0}, {"Portamento between", 0, 1, 1, 0}, {"You play", 0, PLAYERS - 1, 1, 0}, {"F1 records", 0, 1, 1, 0}, {"Instrument portamento", 0, 1, .02f, 0}, {"Instr. portamento between", 0, 1, 1, 0}, {"Save each phrase", 0, 1, 1, 1}, {"Play a saved one", 0, SAVED, 1, 0}, {"Own 1", 0, 1, .02f, .5f}, {"Own 2", 0, 1, .02f, .5f}, {"Own 3", 0, 1, .02f, .5f}, {"Own 4", 0, 1, .02f, .5f}, {"Tail", 0, 1, .02f, .35f}, {"Notes rub together", 0, 1, .02f, .2f},
    {"Grain density", 0, 1, .02f, .7f}, {"Grain crossfade", 0, 1, .02f, 1}, {"Stereo spread", 0, 1, .02f, 1}, {"Grain semitones", -36, 36, 1, 0}, {"Spread over octaves", 0, 3, 1, 0}, {"Pitch scatter", 0, 1, .02f, 0}, {"Grains 1 octave under", 0, 1, .02f, 0}, {"Grains 2 octaves under", 0, 1, .02f, 0}, {"Grains 3 octaves under", 0, 1, .02f, 0}, {"Two octaves under", 0, 1, .02f, 0}, {"Three octaves under", 0, 1, .02f, 0},
    {"Routing", 0, FR_KINDS - 1, 1, 0}, {"Modulation depth", 0, 1, .02f, .5f}, {"Modulator tone", 0, 1, .02f, .6f}, {"A and B plain, beside it", 0, 1, .02f, 0}, {"Second instrument", 0, PW_ALL + 3 + WA_KINDS, 1, 0}, {"Second instrument level", 0, 1, .02f, .8f}, {"Mix, A to B", -1, 1, .05f, 0}, {"Calibrate", 0, 0, 1, 0}, {"Mic trim", -12, 30, 1, 0}, {"Lowest note", 0, 96, 1, 0}, {"Highest note", 0, 108, 1, 0}, {"Steadiness", 0, 4, 1, 1}, {"Sensitivity", 0, 1, .02f, .5f}, {"Formant speed", 0, 1, .02f, .5f},
    {"Octaves", 0, 1, .02f, 0}, {"1 octave down", 0, 1, .02f, .8f}, {"2 octaves down", 0, 1, .02f, 0}, {"3 octaves down", 0, 1, .02f, 0}, {"Octaves' tone", 0, 1, .02f, .7f}, {"Shift 1", -36, 36, 1, 7}, {"Shift 1 level", 0, 1, .02f, 0}, {"Shift 2", -36, 36, 1, 12}, {"Shift 2 level", 0, 1, .02f, 0}, {"Shift glide", 0, 1, .02f, 0},
    {"LFO", 1, 8, 1, 1}, {"Goes to", 0, 200, 1, 0}, {"Amount", -1, 1, .02f, .3f}, {"Speed", 0, 1, .02f, .5f}, {"Sync", 0, 18, 1, 0}, {"Wave", 0, 6, 1, 0}, {"Starts at", 0, 1, .05f, 0}, {"Tempo", 30, 300, 1, 120}, {"Grain sync", 0, 18, 1, 0},
    {"Filter level", 0, 1, .02f, 1}, {"VCF model", 0, PL_N - 1, 1, 0}, {"VCF shape", 0, PS_N - 1, 1, 0}, {"VCF cutoff", 0, 1, .02f, .55f}, {"VCF resonance", 0, 1, .02f, .3f}, {"VCF drive", 0, 1, .02f, 0}, {"VCF follows the note", 0, 1, .02f, .5f}, {"VCF follower", -1, 1, .05f, .3f}, {"VCF follower, up", 0, 1, .02f, .3f}, {"VCF follower, down", 0, 1, .02f, .55f}, {"VCF envelope amount", -1, 1, .05f, 0}, {"VCF attack", 0, 1, .02f, 0}, {"VCF decay", 0, 1, .02f, .4f}, {"VCF sustain", 0, 1, .02f, 0}, {"VCF release", 0, 1, .02f, .4f}, {"VCF drive kind", 0, PV_N - 1, 1, 0}, {"Drive goes", 0, 1, 1, 0}, {"Drive tone", 0, 1, .02f, 1}, {"Drive level", -24, 24, 1, 0}, {"S sounds, how ready", 0, 1, .02f, .5f}, {"S softer", 0, 1, .02f, 0}, {"S in the vocoder", 0, 1, .02f, .6f}, {"CC: S sounds", -1, 119, 1, 18}, {"Brightness scale", 0, 1, 1, 0}, {"S in the synth", 0, 1, .02f, .5f},
    {"Sustainer", 0, 1, .02f, .8f}, {"Strings", 0, 1, .02f, .8f}, {"Smear", 0, 1, .02f, .8f}, {"Drone", 0, 1, .02f, .7f}, {"Shredder", 0, 1, .02f, .8f},
    {"Sustain length", 0, 1, .02f, .6f}, {"Bloom", 0, 1, .02f, .5f}, {"Sustain darkens", 0, 1, .02f, .5f}, {"Sustain, octave beside it", -1, 1, .05f, 0}, {"Sustain width", 0, 1, .02f, .7f},
    {"Strings ring", 0, 1, .02f, .65f}, {"Strings, darker", 0, 1, .02f, .35f}, {"Strings tuned to", 0, WT_KINDS - 1, 1, 0}, {"Strings from", 1, 5, 1, 3}, {"Strings buzz", 0, 1, .02f, 0}, {"Strings width", 0, 1, .02f, .8f},
    {"Smear, how slow", 0, 1, .02f, .5f}, {"Smear blur", 0, 1, .02f, .6f}, {"Smear length", 0, 1, .02f, .6f}, {"Smear darkens", 0, 1, .02f, .4f}, {"Smear width", 0, 1, .02f, 1},
    {"Drone, held for", 0, 1, .02f, .45f}, {"Drone crossfade", 0, 1, .02f, .55f}, {"Drone, darker", 0, 1, .02f, .3f}, {"Drone, octave beside it", -1, 1, .05f, -.4f}, {"Drone sways", 0, 1, .02f, .4f}, {"Drone width", 0, 1, .02f, .7f},
    {"Shred steps", 1, 18, 1, 12}, {"Shred, how much", 0, 1, .02f, .7f}, {"Shred backwards", 0, 1, .02f, .3f}, {"Shred repeats", 0, 1, .02f, .4f}, {"Shred octaves", 0, 1, .02f, .1f}, {"Shred, piece length", 0, 1, .02f, 1}, {"Shred width", 0, 1, .02f, .5f},
    {"Phrase: time", -2, 4, .05f, 1}, {"Phrase: pitch", -24, 24, 1, 0}, {"Phrase: formant", -12, 12, .5f, 0}, {"Phrase: beats", 0, 64, 1, 0}, {"Phrase: character", 0, 1, 1, 0}};
/* ready-made sounds for the mic's synthesis: what differs from the usual */
typedef struct { const char *name; struct { uint8_t p; float v; } set[16]; } Sound;
static const Sound sounds[SOUNDS] = {{"your own", {{0}}},
    {"fold by breath", {{P_RESYN, 0}, {P_SYNTH, .7f}, {P_YWAVE, PY_WEST}, {P_FOLD, .15f}, {P_SYM, .2f}, {P_YCUT, .6f}, {P_YLOUD, .5f}, {P_GATED, .4f}}},
    {"glass", {{P_RESYN, 0}, {P_SYNTH, .7f}, {P_YWAVE, PY_WEST}, {P_FM, .5f}, {P_RATIO, 8}, {P_YCUT, .75f}, {P_YREL, .6f}, {P_GATED, .5f}}},
    {"growl", {{P_RESYN, 0}, {P_SYNTH, .7f}, {P_YWAVE, PY_WEST}, {P_MORPH, .5f}, {P_FOLD, .2f}, {P_FM, .45f}, {P_RATIO, 0}, {P_SYM, .4f}, {P_YCUT, .4f}, {P_YRES, .6f}, {P_YLOUD, .6f}}},
    {"hollow reed", {{P_RESYN, 0}, {P_SYNTH, .7f}, {P_YWAVE, PY_WEST}, {P_MORPH, .25f}, {P_FOLD, .12f}, {P_FM, .2f}, {P_RATIO, 5}, {P_YCUT, .5f}, {P_YRES, .45f}, {P_YBRIGHT, .6f}}},
    {"acid wire", {{P_RESYN, 0}, {P_SYNTH, .7f}, {P_YWAVE, PY_WEST}, {P_MORPH, .75f}, {P_YOCT, -1}, {P_YCUT, .32f}, {P_YRES, .8f}, {P_YDRIVE, .4f}, {P_FENV, .5f}, {P_FDECAY, .45f}, {P_YGLIDE, .25f}, {P_YLOUD, .5f}}},
    {"its own shadow", {{P_OWN, .6f}, {P_RESYN, 0}, {P_SYNTH, .6f}, {P_YWAVE, PY_WEST}, {P_MORPH, 1}, {P_FOLD, .25f}, {P_YOCT, -1}, {P_YCUT, .5f}, {P_YREL, .5f}}},
    {"itself, folded", {{P_RESYN, 0}, {P_SYNTH, .35f}, {P_OWN, .3f}, {P_YWAVE, PY_THRU}, {P_YSHAPE, 0}, {P_FOLD, .45f}, {P_SYM, .3f}, {P_YCUT, .6f}, {P_YRES, .4f}, {P_YLOUD, .5f}}},
    {"low-pass plucks", {{P_RESYN, 0}, {P_SYNTH, .8f}, {P_YWAVE, PY_WEST}, {P_FOLD, .3f}, {P_FM, .25f}, {P_GATED, .9f}, {P_FENV, .4f}, {P_FDECAY, .3f}, {P_YCUT, .45f}, {P_YREL, .55f}, {P_ARP, 5}, {P_HARMONY, FH_TRIAD}}},
    {"warm pad", {{P_RESYN, .3f}, {P_SYNTH, .6f}, {P_YWAVE, PY_WEST}, {P_MORPH, .75f}, {P_YWAVE2, PY_WIDE}, {P_YSHAPE, .4f}, {P_YMIX2, .5f}, {P_YCUT, .42f}, {P_YATT, .55f}, {P_YREL, .7f}, {P_HARMONY, FH_FIFTH}}},
    {"bells from breath", {{P_RESYN, .8f}, {P_SYNTH, .35f}, {P_RSPREAD, .5f}, {P_RBLUR, .55f}, {P_YWAVE, PY_WEST}, {P_FM, .48f}, {P_RATIO, 9}, {P_YREL, .7f}, {P_YCUT, .8f}}},
    {"phase organ", {{P_RESYN, 0}, {P_SYNTH, .7f}, {P_YWAVE, PY_WEST}, {P_MORPH, .3f}, {P_FOLD, .2f}, {P_YFILT, PF_PHASE}, {P_YCUT, .5f}, {P_YRES, .3f}, {P_HARMONY, FH_OCTAVE}, {P_YLOUD, .3f}}},
    {"singing machine", {{P_RESYN, 0}, {P_SYNTH, .8f}, {P_YWAVE, PY_WEST}, {P_MORPH, .75f}, {P_YFILT, PF_MOUTH}, {P_YRES, .5f}, {P_YDRIVE, .2f}}},
    {"robot chord", {{P_RESYN, 0}, {P_SYNTH, 0}, {P_VOC, .9f}, {P_YWAVE, PY_WIDE}, {P_YSHAPE, .5f}, {P_HARMONY, FH_TRIAD}}},
    {"torn metal", {{P_RESYN, .5f}, {P_RSPREAD, .7f}, {P_SYNTH, .3f}, {P_YWAVE, PY_RING}, {P_YSHAPE, .35f}, {P_YDIRT, PD_FOLD}, {P_YDRIVE, .45f}, {P_YFILT, PF_WIDE}, {P_YCUT, .55f}, {P_YRES, .5f}}},
    {"cloud of itself", {{P_OWN, .4f}, {P_RESYN, .5f}, {P_RBLUR, .7f}, {P_RHARM, .5f}, {P_SYNTH, 0}, {P_TEX, .7f}, {P_TPITCH, PG_STACK}, {P_TREACH, .6f}}},
    {"crushed bass", {{P_RESYN, 0}, {P_SYNTH, .8f}, {P_YWAVE, PY_WEST}, {P_MORPH, .5f}, {P_YOCT, -2}, {P_YDIRT, PD_CRUSH}, {P_YDRIVE, .5f}, {P_FOLD, .2f}, {P_YCUT, .5f}, {P_YRES, .3f}, {P_FENV, .3f}}},
    {"slow wash", {{P_OWN, .4f}, {P_RESYN, 0}, {P_SYNTH, 0}, {P_TEX, .8f}, {P_TSIZE, .9f}, {P_TDENS, .84f}, {P_TREACH, .6f}, {P_TSCAT, .08f}, {P_TSUB1, .4f}}},
    {"scattered octaves", {{P_OWN, .4f}, {P_RESYN, 0}, {P_SYNTH, 0}, {P_TEX, .8f}, {P_TSIZE, .44f}, {P_TDENS, .6f}, {P_TFADE, .3f}, {P_TREACH, .5f}, {P_TOCT, 2}, {P_TSUB2, .3f}}},
    {"ringing twin", {{P_OWN, .3f}, {P_RESYN, .7f}, {P_SYNTH, .7f}, {P_YWAVE, PY_WEST}, {P_YSTEP2, 7}, {P_YWAVE2, PY_WEST}, {P_YMIX2, .5f}, {P_YCUT, .8f}, {P_YREL, .5f}, {P_ROUTE, FR_RING}, {P_XDEPTH, .8f}}},
    {"synth into a cloud", {{P_OWN, .4f}, {P_RESYN, 0}, {P_SYNTH, .7f}, {P_YWAVE, PY_WEST}, {P_MORPH, .75f}, {P_YCUT, .5f}, {P_YREL, .5f}, {P_TEX, .8f}, {P_TSIZE, .75f}, {P_TDENS, .8f}, {P_TREACH, .5f}, {P_TOCT, 1}, {P_ROUTE, FR_A_IN_B}}},
    {"your own bass", {{P_OWN, .7f}, {P_RESYN, 0}, {P_SYNTH, 0}, {P_OCT, .8f}, {P_O1, .8f}, {P_O2, .5f}, {P_OTONE, .55f}}},
    {"organ of you", {{P_OWN, .6f}, {P_RESYN, 0}, {P_SYNTH, 0}, {P_OCT, .7f}, {P_O1, .7f}, {P_OS1, 12}, {P_OL1, .5f}, {P_OS2, 19}, {P_OL2, .3f}, {P_OTONE, .8f}}},
    {"you, through a filter", {{P_OWN, 0}, {P_RESYN, 0}, {P_SYNTH, 0}, {P_FILT, 1}, {P_KMODEL, PL_MOOG}, {P_KCUT, .3f}, {P_KRES, .5f}, {P_KTRACK, 0}, {P_KFOL, .7f}, {P_KFUP, .3f}, {P_KFDOWN, .55f}}},
    {"partials, filtered", {{P_OWN, 0}, {P_RESYN, .8f}, {P_SYNTH, 0}, {P_FILT, 1}, {P_KMODEL, PL_CEM}, {P_KCUT, .35f}, {P_KRES, .55f}, {P_KFOL, .3f}, {P_KENV, .3f}, {P_KDEC, .45f}}}};
static _Atomic float val[P_N]; static float g(int i) { return atomic_load_explicit(&val[i], memory_order_relaxed); }
static _Atomic float stick[4]; static atomic_int frozen, panic_, run = 1;
static PwSynth syn[2]; static Fx fx; static Tape tape; static Flex flex; static float mic_in[8192], mic_l[8192], mic_r[8192], mic_f[PN_FEEDS][8192], feed_now[PN_FEEDS][4096]; static atomic_uint in_w, out_w; static unsigned out_r; static sem_t go; static atomic_uint late;
static _Atomic float m_in, m_out, m_load; static struct { uint8_t b[3], n, dm; } evq[512]; static atomic_uint ev_w, ev_r; static _Atomic float h_hz[PN_VOICES], h_val[PM_CCS], h_form[2], h_sure, h_band[64]; static atomic_uint m_on; static atomic_int phrase_go, phrase_is; static _Atomic float phrase_s;
static pthread_mutex_t evm = PTHREAD_MUTEX_INITIALIZER, txm = PTHREAD_MUTEX_INITIALIZER;
static void ev_put(const uint8_t *b, int n, int dm) { pthread_mutex_lock(&evm); unsigned w = atomic_load(&ev_w); if (w - atomic_load(&ev_r) < 512) { memcpy(evq[w & 511].b, b, n); evq[w & 511].n = n, evq[w & 511].dm = dm; atomic_store(&ev_w, w + 1); } pthread_mutex_unlock(&evm); }
/* out: to one port by name, or to all but the one that is playing, so nothing goes back where it came from */
enum { S_OFF, S_MPE, S_ONE, S_CHORDS }; static atomic_int to_dev = -1, from_dev = -1; static char to_name[40]; static PnMpe mpe;
static atomic_uint dm48;           /* a bit for each port that is a DM48X: it never says it sends a channel for each hole */
static int is_dm(int dev) { return dev >= 0 && dev < 32 && atomic_load(&dm48) >> dev & 1; }
static int how(int dm) { int h = g(P_MPE); return h == PZ_AUTO && dm ? PZ_EACH : h; }
static void tx(void *u, const uint8_t *m, int n) { (void)u; int d = atomic_load(&to_dev); if (d >= 0) midi_send_to(d, m, n); else if (d == -1) { int f = (int)g(P_MODE) == M_HORN ? atomic_load(&from_dev) : -1; midi_send_except(f, m, n); } }
static void to_port(void *u, int a, int b, int c) { uint8_t m[3] = {a, b, c < 0 ? 0 : c}; tx(u, m, c < 0 ? 2 : 3); }
/* the notes that play the synthesis effect, when MIDI does: a slot each, bent and tuned */
static _Atomic float play_hz[PY_VOICES]; static atomic_uint play_hit; static atomic_int play_clear;
static void played(int hw, const uint8_t *m, int n)
{
    static struct { int on, ch, note; unsigned t; } k[PY_VOICES]; static PnZone z; static float bend[16]; static int first = 1; static unsigned t; if (first) pz_init(&z), first = 0;
    int hi = m[0] & 0xf0, c = m[0] & 15; if (atomic_exchange(&play_clear, 0)) memset(k, 0, sizeof k), pz_quiet(&z); if (n < 3) return;
    if (hi == 0x90 && m[2]) { if (pz_note(&z, c, m[1], 1) > 0) bend[0] = 0; int b = -1; for (int i = 0; i < PY_VOICES; i++) if (k[i].on && k[i].ch == c && k[i].note == m[1]) b = i; for (int i = 0; i < PY_VOICES && b < 0; i++) if (!k[i].on) b = i; if (b < 0) { b = 0; for (int i = 1; i < PY_VOICES; i++) if (k[i].t < k[b].t) b = i; } k[b].on = 1; k[b].ch = c; k[b].note = m[1]; k[b].t = ++t; atomic_fetch_or(&play_hit, 1u << b); }
    else if (hi == 0x80 || hi == 0x90) { pz_note(&z, c, m[1], 0); for (int i = 0; i < PY_VOICES; i++) if (k[i].ch == c && k[i].note == m[1]) k[i].on = 0; }
    else if (hi == 0xe0) bend[c] = ((m[1] | m[2] << 7) - 8192) / 8192.f;
    else if (hi == 0xb0) { if (pz_cc(&z, c, m[1], m[2])) return; if (m[1] == 120 || m[1] == 123) memset(k, 0, sizeof k), pz_quiet(&z); } else return;
    float tune[12]; pt_get(g(P_TUNE), g(P_KEY), tune);
    for (int i = 0; i < PY_VOICES; i++) { float x = 0; if (k[i].on) { int a = k[i].ch, b = pz_master(&z, hw, a); x = k[i].note + tune[k[i].note % 12] + bend[a] * pz_range(&z, hw, a, g(P_BEND)) + (b >= 0 && b != a ? bend[b] * pz_range(&z, hw, b, g(P_BEND)) : 0); x = 440 * powf(2, (x - 69) / 12); } atomic_store(&play_hz[i], x); }
}
/* any of the effect's settings can be moved by something heard in the sound: which, and how far (of its whole range) */
enum { MV_NONE, MV_LOUD, MV_BREATH, MV_BRIGHT, MV_THROAT, MV_JAW, MV_TONGUE, MV_NOTE, MV_WAVE, MV_HOLLOW, MV_ROUGH, MV_FOLLOW, MV_LFO, MV_HISS = MV_LFO + 8, MV_VOICED, MV_N }; static const char *const movers[MV_N] = {"nothing", "loudness", "breath noise", "brightness", "the middle's brightness", "jaw (1st formant)", "tongue (2nd formant)", "how high the note is", "a slow wave", "hollowness", "roughness, growl", "the envelope follower", "LFO 1", "LFO 2", "LFO 3", "LFO 4", "LFO 5", "LFO 6", "LFO 7", "LFO 8", "s sounds", "a voice, not an s"};
static atomic_int mv_by[P_N]; static _Atomic float mv_far[P_N];
static int movable(int i) { return i != P_ZBEATS && i != P_ZKIND && ((i >= P_OWN && i <= P_TEX) || (i >= P_RPITCH && i <= P_RSPEED) || i == P_YSHAPE || (i >= P_YCUT && i <= P_YGLIDE) || i == P_TSIZE || i == P_TREACH || i == P_YSTEP2 || i == P_YMIX2 || i == P_YDRIVE || i == P_ARP || i == P_WAVE || i == P_MORPH || i == P_FM || (i >= P_FEEDBACK && i <= P_FDECAY) || i == P_EATT || i == P_ESUS || i == P_EREL || i == P_FOPEN || (i >= P_MORE && i != P_TOCT && i != P_ROUTE && i != P_MODEL2 && i != P_LEVEL2 && (i < P_CAL || i > P_MARKS) && (i < P_LFO || (i >= P_FILT && i != P_KMODEL && i != P_KSHAPE && i != P_VKIND && i != P_VAFTER && i != P_SREADY && i != P_CC7 && i != P_BSCALE && i != P_GTUNE && i != P_GLOW && i != P_CSTEP)))); }
/* ---- eight slow oscillators. Each goes to one setting by itself, and to any others that say it moves them. Free, or in time with a MIDI clock (or the
 * tempo set here). to: a setting, or P_N + 0..9, the own settings of the instruments that are engines A and B */
#define LFOS 8
enum { LW_SINE, LW_TRI, LW_UP, LW_DOWN, LW_SQUARE, LW_STEPS, LW_DRIFT };
static struct { atomic_int to; _Atomic float f[5], now, at; atomic_uint turn; } lfo[LFOS];       /* f: amount, speed, sync, wave, where it starts; now: -1..1 */
static const float l_div[19] = {0, 32, 16, 8, 4, 3, 2, 1.5f, 4 / 3.f, 1, .75f, 2 / 3.f, .5f, .375f, 1 / 3.f, .25f, 1 / 6.f, .125f, 1 / 12.f};       /* in beats */
static const char *const l_name[19] = {"off", "8 bars", "4 bars", "2 bars", "1 bar", "1/2 dotted", "1/2", "1/4 dotted", "1/2 triplet", "1/4", "1/8 dotted", "1/4 triplet", "1/8", "1/16 dotted", "1/8 triplet", "1/16", "1/16 triplet", "1/32", "1/32 triplet"};
static float l_hz(float x) { return .02f * powf(1000, x); }
static double c_beat; static float c_bpm; static int c_n, c_run; static uint64_t c_at; static pthread_mutex_t c_m = PTHREAD_MUTEX_INITIALIZER; static _Atomic float tempo_now;
/* the clock, from any port: 24 to a beat. The tempo is over the last beat or so; a port that isn't the one being followed is left alone while that one runs */
static void clocked(int dev, uint8_t b, int pos, uint64_t t, void *u)
{
    static int who = -1; static uint64_t ring[24]; (void)u; pthread_mutex_lock(&c_m); if (dev != who && t - c_at < 1000000000ull) { pthread_mutex_unlock(&c_m); return; } if (dev != who) who = dev, c_n = 0;
    if (b == 0xf8) { if (c_n && t - c_at > 1000000000ull) c_n = 0; int back = c_n < 23 ? c_n : 23; if (back > 2) { float q = 60e9f * back / 24 / (float)(t - ring[(c_n - back) % 24]); if (q > 20 && q < 400) c_bpm = q; } ring[c_n++ % 24] = t; if (c_n > 1 << 20) c_n -= 24 << 10; if (c_run) c_beat += 1 / 24.; c_at = t; }
    else if (b == 0xfa) c_beat = -1 / 24., c_run = 1; else if (b == 0xfb) c_run = 1; else if (b == 0xfc) c_run = 0; else if (b == 0xf2) c_beat = pos / 4. - 1 / 24.; pthread_mutex_unlock(&c_m);
}
static float l_rand(unsigned k) { k = k * 2654435761u ^ k >> 13; k = (k ^ k >> 15) * 2246822519u; return (k >> 8) / 8388608.f - 1; }
static atomic_int light;       /* how short time is in the audio thread: 1 over half of it used, 2 over two thirds. The engines that have many of something then have fewer */
static double beat_now; static float beat_bpm; static int beat_on;      /* the clock, for the phrase */
static double cut_pos, cut_inc;      /* the shredder's place in the beat, in its steps, where this piece starts, and how much a sample is */
static int grain_tick = -1;      /* where in this piece the grains start, when they are in time */
/* a wave at p of its k-th time round */
static float l_wave(int w, float p, unsigned k)
{
    switch (w) { case LW_SINE: return sinf(6.2831853f * p); case LW_TRI: return p < .25f ? 4 * p : p < .75f ? 2 - 4 * p : 4 * p - 4; case LW_UP: return 2 * p - 1; case LW_DOWN: return 1 - 2 * p; case LW_SQUARE: return p < .5f ? 1 : -1; case LW_STEPS: return l_rand(k); default: { float q = p * p * (3 - 2 * p); return l_rand(k) + (l_rand(k + 1) - l_rand(k)) * q; } }
}
static void lfos(int n)               /* the audio thread, once a piece */
{
    static double beat, last; static float ph[LFOS]; static unsigned turn[LFOS]; struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); uint64_t t = ts.tv_sec * 1000000000ull + ts.tv_nsec; float bpm = g(P_TEMPO); double is = 0; int follows = 0;
    if (!pthread_mutex_trylock(&c_m)) { if (c_at && t > c_at && t - c_at < 1000000000ull && c_bpm > 0) { bpm = c_bpm; follows = c_run; float part = (t - c_at) * 1e-9f * bpm / 60; is = c_beat + (part < 1 / 24.f ? part : 1 / 24.f); } pthread_mutex_unlock(&c_m); }
    beat += n / 48000. * bpm / 60; if (follows) { double e = is - beat; beat = fabs(e) > .25 ? is : beat + e * .05; } if (beat < 0) beat = 0; atomic_store(&tempo_now, bpm); beat_now = beat; beat_bpm = bpm; beat_on = follows;
    { int s = g(P_TSYNC); grain_tick = -1; if (s > 0) { double a = last / l_div[s], b = beat / l_div[s]; if (floor(b) != floor(a)) { double at = b > a ? (floor(b) - a) / (b - a) * n : 0; grain_tick = at < 0 ? 0 : at > n - 1 ? n - 1 : (int)at; } } last = beat; } { const float d = l_div[(int)g(P_CSTEP)]; cut_inc = bpm / 60. / 48000 / d; cut_pos = beat / d - cut_inc * n; }
    for (int i = 0; i < LFOS; i++) { float p, start = atomic_load(&lfo[i].f[4]); unsigned k; int s = atomic_load(&lfo[i].f[2]), w = atomic_load(&lfo[i].f[3]); if (s > 0 && s < 19) { double x = beat / l_div[s] + start; k = (unsigned)(long long)x; p = x - floor(x); ph[i] = p; turn[i] = k; } else { ph[i] += l_hz(atomic_load(&lfo[i].f[1])) * n / 48000; while (ph[i] >= 1) ph[i] -= 1, turn[i]++; p = ph[i] + start; k = turn[i]; if (p >= 1) p -= 1, k++; }
        k += 7919u * i; float y = l_wave(w, p, k); atomic_store(&lfo[i].at, p); atomic_store(&lfo[i].turn, k);
        static float was[LFOS]; was[i] += (y - was[i]) * (n < 96 ? n / 96.f : 1); atomic_store(&lfo[i].now, was[i]); }       /* an edge takes 2 ms: no click */
}
static float lfo_on(int id) { float x = 0; for (int i = 0; i < LFOS; i++) if (atomic_load_explicit(&lfo[i].to, memory_order_relaxed) == id) x += .5f * atomic_load(&lfo[i].f[0]) * atomic_load(&lfo[i].now); return x; }
/* a setting with what the LFOs do to it */
static float gl(int i) { float d = lfo_on(i), v = g(i); if (d == 0) return v; v += d * (par[i].hi - par[i].lo); return v < par[i].lo ? par[i].lo : v > par[i].hi ? par[i].hi : v; }
static int area(void);
static float gm(int i)
{
    int by = atomic_load_explicit(&mv_by[i], memory_order_relaxed); float v = gl(i), x; if (by == MV_NONE) return v;
    if (by == MV_LOUD) { x = (20 * log10f(atomic_load(&fx.loud) + 1e-6f) + 48) / 42; x = x < 0 ? 0 : x > 1 ? 1 : x; } else if (by == MV_HISS) x = atomic_load(&fx.sib); else if (by == MV_VOICED) x = 1 - atomic_load(&fx.mute); else if (by == MV_BRIGHT && area() == M_HORN) x = atomic_load(&fx.bright); else if (by == MV_HOLLOW) x = atomic_load(&fx.hollow); else if (by == MV_FOLLOW) x = atomic_load(&fx.follow); else if (by == MV_ROUGH) x = atomic_load(&fx.rough); else if (by == MV_NOTE) { x = log2f(atomic_load(&fx.last) / 82.4f) / 4; x = x < 0 ? 0 : x > 1 ? 1 : x; } else if (by == MV_WAVE) x = .5f + .5f * sinf(6.2831853f * atomic_load(&fx.slow)); else if (by >= MV_LFO) x = .5f + .5f * atomic_load(&lfo[by - MV_LFO].now); else x = atomic_load(&h_val[by - 1]);
    v += x * atomic_load(&mv_far[i]) * (par[i].hi - par[i].lo); return v < par[i].lo ? par[i].lo : v > par[i].hi ? par[i].hi : v;
}
/* the effect's settings, the same for both of its threads */
static int area(void) { return g(P_MODE); }
static int engine(int k) { return g(k ? P_ENGINE2 : P_ENGINE); }        /* the mic's */
static int layer_at(int k) { int e = engine(k); return e >= E_WASH ? P_WSUS + e - E_WASH : e == E_FILT ? P_FILT : e >= E_INST ? k ? P_LEVEL2 : P_LEVEL : e == E_RESYN ? P_RESYN : e == E_VOC ? P_VOC : e == E_GRAINS ? P_TEX : e == E_OCT ? P_OCT : e == E_NONE ? -1 : P_SYNTH; }
/* the instrument that is engine A or B, -1: it isn't one */
static int inst_at(int k) { if (area() == M_FX) { int e = engine(k); return e >= E_INST && e < E_FILT ? e - E_INST : -1; } if (area() != M_HORN) return -1; int m = k ? (int)g(P_MODEL2) - 1 : (int)g(P_MODEL); return m < PW_ALL ? m : -1; }
static int own_at(int k) { int m = inst_at(k) - PW_MODELS; return m >= 0 && m < PX_KINDS ? m : -1; }        /* and whose settings of its own it has */
static int place_at(int k) { int m = inst_at(k); if (area() == M_HORN) return m >= PW_SYNTH ? FL_SYNTH : m >= 0 ? k ? FL_INST2 : FL_INST : k && g(P_MODEL2) > PW_ALL ? g(P_MODEL2) > PW_ALL + 3 ? FL_WASH + (int)g(P_MODEL2) - PW_ALL - 4 : g(P_MODEL2) > PW_ALL + 2 ? FL_FILT : g(P_MODEL2) > PW_ALL + 1 ? FL_OCT : FL_GRAINS : FL_NONE; int e = engine(k); return m >= 0 ? k ? FL_INST2 : FL_INST : e >= E_WASH ? FL_WASH + e - E_WASH : e == E_RESYN ? FL_RESYN : e == E_VOC ? FL_VOC : e == E_GRAINS ? FL_GRAINS : e == E_OCT ? FL_OCT : e == E_FILT ? FL_FILT : e == E_NONE ? FL_NONE : FL_SYNTH; }
static int is_wash(int place) { return place >= FL_WASH && place < FL_INST; }
static int routed(void) { int a = place_at(0), b = place_at(1), q = g(P_ROUTE); return area() == M_HORN && (b == FL_GRAINS || b == FL_OCT || is_wash(b)) && q == FR_B_IN_A ? FR_MIX : fx_routed(a, b, q); }       /* there the grains are made of A anyway */
static int runs(int layer) { if (area() == M_HORN) return layer == P_SYNTH ? place_at(0) == FL_SYNTH || place_at(1) == FL_SYNTH : layer == P_TEX ? place_at(1) == FL_GRAINS : layer == P_OCT ? place_at(1) == FL_OCT : layer == P_FILT ? place_at(1) == FL_FILT : layer >= P_WSUS && layer <= P_WCUT ? place_at(1) == FL_WASH + layer - P_WSUS : layer == P_LEVEL ? 1 : layer == P_LEVEL2 && inst_at(1) >= 0; return layer_at(0) == layer || layer_at(1) == layer; }         /* two at most, so that there is time for them */
static int mono(void) { int a = engine(0), b = engine(1); return (a == E_MONO || b == E_MONO) && a != E_POLY && b != E_POLY; }
static const float ratios[12] = {.5f, 2.f / 3, 1, 1.5f, 2, 2.5f, 3, 3.5f, 4, 5.07f, 7, 9};
/* the washes' settings, 0..1, in seconds and times */
static float u_time(float x) { return .5f * powf(120, x); } static float u_bloom(float x) { return .01f * powf(300, x); } static float g_long(float x) { return .3f * powf(100, x); } static float m_slow(float x) { return 2 * powf(32, x); } static float m_long(float x) { return .5f * powf(60, x); } static float n_catch(float x) { return .1f * powf(30, x); } static float n_fade(float x) { return .05f * powf(200, x); }
static void fx_params(FxParams *p)
{
    float st[4]; for (int i = 0; i < 4; i++) st[i] = atomic_load(&stick[i]); float gt = g(P_GATE), sh = gm(P_YSHAPE) + .5f * st[2], cu = gm(P_YCUT) + .4f * st[3], ha = gm(P_RHARM) + (st[1] > 0 ? st[1] : 0);
    *p = (FxParams){.own = gm(P_OWN), .resyn = gm(P_RESYN), .synth = gm(P_SYNTH), .voc = gm(P_VOC), .from = g(P_FROM), .chords = g(P_CHORDS) > .5f && !player[(int)g(P_PLAYER)].one, .octaves = (int)g(P_PLAYER) == 1, .lo = player[(int)g(P_PLAYER)].lo, .hi = player[(int)g(P_PLAYER)].hi, .gate = .001f + gt * gt * .1f, .freeze = atomic_load(&frozen), .harmony = g(P_HARMONY), .keep = g(P_KEEP) > .5f, .arp = gm(P_ARP), .order = g(P_ORDER), .wave = gm(P_WAVE), .sens = g(P_FSENS), .up = g(P_FUP), .down = g(P_FDOWN),
        .R = {.pitch = gm(P_RPITCH), .formant = gm(P_RFORM) + 12 * st[0], .speed = gm(P_RSPEED), .spread = gm(P_RSPREAD), .blur = gm(P_RBLUR), .detail = gm(P_RDETAIL), .breath = 2 * gm(P_RBREATH), .harm = ha > 1 ? 1 : ha, .sub = {gm(P_RSUB), gm(P_RSUB2), gm(P_RSUB3)}, .pull = gm(P_RPULL), .scale = g(P_NOTES), .key = g(P_KEY)},
        .Y = {.wave = g(P_YWAVE), .octave = g(P_YOCT), .shape = sh < 0 ? 0 : sh > 1 ? 1 : sh, .cutoff = cu < 0 ? 0 : cu > 1 ? 1 : cu, .res = gm(P_YRES), .loud = gm(P_YLOUD), .bright = gm(P_YBRIGHT), .attack = gm(P_YATT), .release = gm(P_YREL), .glide = gm(P_YGLIDE), .voices = g(P_YVOICES), .wave2 = g(P_YWAVE2), .step2 = gm(P_YSTEP2), .mix2 = gm(P_YMIX2), .filter = g(P_YFILT), .dirt = g(P_YDIRT), .drive = gm(P_YDRIVE), .morph = gm(P_MORPH), .fm = gm(P_FM), .ratio = ratios[(int)g(P_RATIO)], .feedback = gm(P_FEEDBACK), .fold = gm(P_FOLD), .symmetry = gm(P_SYM), .gate = gm(P_GATED), .env = gm(P_FENV), .decay = gm(P_FDECAY), .attack2 = gm(P_EATT), .sustain = gm(P_ESUS), .release2 = gm(P_EREL), .legato = g(P_LEGATO) > .5f, .onlyslur = g(P_ONLYSLUR) > .5f, .open = gm(P_FOPEN)},
        .G = {.amount = gm(P_TEX), .size = gm(P_TSIZE), .reach = gm(P_TREACH), .pitch = g(P_TPITCH), .dense = gm(P_TDENS), .fade = gm(P_TFADE), .wide = gm(P_TWIDE), .semis = gm(P_TSEMI), .octaves = g(P_TOCT), .sync = g(P_TSYNC) > 0, .tick = grain_tick, .scatter = gm(P_TSCAT), .sub = {gm(P_TSUB1), gm(P_TSUB2), gm(P_TSUB3)}}};
    p->a = place_at(0); p->b = place_at(1); p->route = g(P_ROUTE); p->instr[0] = inst_at(0) >= 0; p->instr[1] = inst_at(1) >= 0; const int inst = p->instr[0] + p->instr[1] > 0; p->ease = powf(2.5f, 2 * g(P_SENSE) - 1); p->firm = (int)g(P_STEADY) - 1; { float a = g(P_LOW), b = g(P_HIGH); if (a > 0) p->lo = 440 * powf(2, (a - 69.5f) / 12); if (b > 0) p->hi = 440 * powf(2, (b - 68.5f) / 12); if (p->lo > 0 && p->hi <= 0) p->hi = 4400; if (p->hi > 0 && p->lo <= 0) p->lo = 65; if (p->hi < p->lo * 1.1f) p->hi = p->lo * 1.1f; } p->balance = gm(P_BALANCE); p->depth = gm(P_XDEPTH); p->tone = gm(P_XTONE); p->plain = gm(P_XPLAIN);
    p->oct = runs(P_OCT) ? gm(P_OCT) : 0; p->O = (PoParams){.under = {gm(P_O1), gm(P_O2), gm(P_O3)}, .tone = gm(P_OTONE), .shift = {gm(P_OS1), gm(P_OS2)}, .level = {gm(P_OL1), gm(P_OL2)}, .glide = g(P_OGLIDE) > 0 ? py_slide(g(P_OGLIDE)) : 0};
    p->ready = g(P_SREADY); p->soft = gm(P_SSOFT); p->sing = gm(P_SVOC); p->spit = gm(P_SSYN);
    p->filt = runs(P_FILT) ? gm(P_FILT) : 0; p->V = (PlParams){.kind = g(P_VKIND), .after = g(P_VAFTER) > .5f, .tone = gm(P_VTONE), .level = gm(P_VLEVEL), .model = g(P_KMODEL), .shape = g(P_KSHAPE), .cut = gm(P_KCUT), .res = gm(P_KRES), .drive = gm(P_KDRIVE), .track = gm(P_KTRACK), .follow = gm(P_KFOL), .up = g(P_KFUP), .down = g(P_KFDOWN), .env = gm(P_KENV), .attack = gm(P_KATT), .decay = gm(P_KDEC), .sustain = gm(P_KSUS), .release = gm(P_KREL)};
    p->light = atomic_load(&light);
    for (int k = 0; k < WA_KINDS; k++) p->wash[k] = runs(P_WSUS + k) ? gm(P_WSUS + k) : 0;
    if (runs(P_WSUS)) p->wp[WA_SUSTAIN] = (WaParams){.length = u_time(gm(P_ULEN)), .bloom = u_bloom(gm(P_UBLOOM)), .dark = gm(P_UDARK), .octave = gm(P_UOCT), .wide = gm(P_UWIDE)};
    if (runs(P_WSTR)) p->wp[WA_STRINGS] = (WaParams){.length = g_long(gm(P_GLEN)), .dark = gm(P_GDARK), .tuned = g(P_GTUNE), .low = g(P_GLOW), .buzz = gm(P_GBUZZ), .wide = gm(P_GWIDE), .scale = g(P_NOTES), .key = g(P_KEY)};
    if (runs(P_WSME)) p->wp[WA_SMEAR] = (WaParams){.slow = m_slow(gm(P_MSLOW)), .blur = gm(P_MBLUR), .length = m_long(gm(P_MLEN)), .dark = gm(P_MDARK), .wide = gm(P_MWIDE)};
    if (runs(P_WDRO)) p->wp[WA_DRONE] = (WaParams){.catch_ = n_catch(gm(P_NCATCH)), .bloom = n_fade(gm(P_NFADE)), .dark = gm(P_NDARK), .octave = gm(P_NOCT), .sway = gm(P_NSWAY), .wide = gm(P_NWIDE)};
    if (runs(P_WCUT)) p->wp[WA_SHRED] = (WaParams){.pos = cut_pos, .inc = cut_inc, .chance = gm(P_CMUCH), .back = gm(P_CBACK), .again = gm(P_CAGAIN), .jump = gm(P_CJUMP), .gate = .1f + .9f * gm(P_CGATE), .wide = gm(P_CWIDE)};
    if (!runs(P_RESYN)) p->resyn = 0; if (!runs(P_VOC)) p->voc = 0; if (!runs(P_SYNTH)) p->synth = 0; if (!runs(P_TEX)) p->G.amount = 0;        /* what isn't chosen isn't run */
    if (mono()) p->Y.voices = 1; if (mono() && !p->resyn && !p->voc && !inst) p->chords = 0;
    int asks = inst || p->wash[WA_SUSTAIN] > 0 || p->wash[WA_DRONE] > 0 || (p->wash[WA_STRINGS] > 0 && (int)g(P_GTUNE) == WT_HEARD) || (p->filt > 0 && p->V.track > 0) || p->resyn > 0 || ((p->voc > 0 || p->synth > 0) && (p->from == FX_HEARD || p->Y.wave == PY_SOURCE || p->Y.wave2 == PY_SOURCE || p->Y.morph > .74f)); for (int i = 0; i < P_N && !asks; i++) { int by = atomic_load(&mv_by[i]); asks = by == MV_NOTE || by == MV_HOLLOW; } p->deaf = !asks && g(P_OUT) < .5f;
    pt_get(g(P_TUNE), g(P_KEY), p->R.tune);
    if (p->from == FX_PLAYED) { p->nplay = PY_VOICES; for (int i = 0; i < PY_VOICES; i++) p->play[i] = atomic_load(&play_hz[i]), p->vol[i] = p->play[i] > 0; }
    if (p->from == FX_DRONE) { float d = g(P_DRONE); p->nplay = 1; p->play[0] = 440 * powf(2, ((d < 1 ? 13 : d) + 23 - 69) / 12); p->vol[0] = 1; }
}
/* on brickio's reader thread, as the bytes arrive */
static struct { uint8_t st, d[2]; int nd, sx; } rp[48]; static PsHeld snapped;
/* the Korg nanos (nano_...): what they send goes to the screen's thread, which has the settings */
static atomic_uint nano_ctl, nano_key; static uint8_t nanoq[256][3]; static atomic_uint nano_w; static unsigned nano_r;
static int nano_takes(int dev, const uint8_t *m)        /* 1: it was for the settings, not a note or a breath to play */
{
    if (dev >= 32) return 0; int ctl = atomic_load(&nano_ctl) >> dev & 1, key = atomic_load(&nano_key) >> dev & 1, hi = m[0] & 0xf0, ch = m[0] & 15, pad = ch == 9 && (hi == 0x90 || hi == 0x80); if (!ctl && !key) return 0;
    if (key && !pad && !(hi == 0xb0 && ((m[1] >= 16 && m[1] <= 18) || (m[1] >= 20 && m[1] <= 27) || (m[1] == 1 && (int)g(P_MODE) != M_HORN)))) return 0; if (hi != 0xb0 && !(key && pad)) return ctl;
    unsigned w = atomic_load(&nano_w); nanoq[w & 255][0] = key ? 0x40 | pad << 5 : ch >= 10 && ch <= 14 ? ch - 10 : 0; nanoq[w & 255][1] = m[1]; nanoq[w & 255][2] = hi == 0x80 ? 0 : m[2]; atomic_store(&nano_w, w + 1); return 1;
}
static void raw(int dev, const uint8_t *b, int n, uint64_t t, void *u)
{
    (void)t; (void)u; if (dev < 0 || dev >= 48) return;
    for (int i = 0; i < n; i++) { uint8_t x = b[i]; if (x >= 0xf8) continue;
        if (x & 0x80) { rp[dev].sx = x == 0xf0; rp[dev].st = x < 0xf0 ? x : 0; rp[dev].nd = 0; continue; }
        if (rp[dev].sx || !rp[dev].st) continue;
        rp[dev].d[rp[dev].nd++] = x; int need = (rp[dev].st & 0xe0) == 0xc0 ? 1 : 2; if (rp[dev].nd < need) continue;
        uint8_t m[3] = {rp[dev].st, rp[dev].d[0], need > 1 ? rp[dev].d[1] : 0}; rp[dev].nd = 0; if (nano_takes(dev, m) || (int)g(P_MODE) == M_MIC) continue; if ((int)g(P_MODE) == M_FX) { atomic_store(&m_on, SDL_GetTicks()); played(how(is_dm(dev)), m, need + 1); continue; }
        atomic_store(&from_dev, dev); atomic_store(&m_on, SDL_GetTicks()); if (!ps_midi(&snapped, g(P_NOTES), g(P_KEY), m, need + 1)) continue;
        ev_put(m, need + 1, is_dm(dev));
        int s = g(P_OUT); if (s == S_MPE) { pthread_mutex_lock(&txm); pt_get(g(P_TUNE), g(P_KEY), mpe.tune); pe_in(&mpe, how(is_dm(dev)), g(P_BEND), m, need + 1, tx, 0); pthread_mutex_unlock(&txm); } else if (s >= S_ONE) tx(0, m, need + 1); }
}
static void ftz(void) {
#if defined(__aarch64__)
    uint64_t f; __asm__ volatile("mrs %0, fpcr" : "=r"(f)); __asm__ volatile("msr fpcr, %0" : : "r"(f | 1u << 24));
#endif
}
static void *worker(void *u)
{
    (void)u; ftz(); struct sched_param sp = {60}; pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp); Pn *s = malloc(pn_size()); pn_init(s); Pm mo; pm_init(&mo); PmParams op; pm_defaults(&op, PM_MPE); int sent = 0; static float in[512], l[512], r[512], fd[PN_FEEDS][512]; float *const fp[PN_FEEDS] = {fd[0], fd[1], fd[2], fd[3]}; unsigned rd = 0; int was = -1;
    while (atomic_load(&run)) { sem_wait(&go); unsigned w = atomic_load(&in_w); if (w - rd < 512) continue; if (w - rd > 4096) rd = w - 512, atomic_fetch_add(&late, 1);
        for (int i = 0; i < 512; i++) in[i] = mic_in[(rd + i) & 8191]; int mode = g(P_MODE); if (mode == M_FX && atomic_load(&fx.fed)) for (int i = 0; i < 512; i++) in[i] = fx.alt[(rd + i - FX_LATE) & 8191]; rd += 512;
        if (mode == M_HORN) { if (was > 0) { if (sent) pm_off(&mo, &op, to_port, 0); sent = 0; pn_panic(s); } was = mode; atomic_store(&out_w, atomic_load(&out_w) + 512); continue; }
        if (atomic_load(&panic_) & 2) { atomic_fetch_and(&panic_, ~2); pn_panic(s); pr_quiet(&fx.pr); if (sent) pm_off(&mo, &op, to_port, 0); }
        int so = g(P_OUT); if (so != sent) { if (sent) pm_off(&mo, &op, to_port, 0); pm_init(&mo); pm_defaults(&op, so == S_ONE ? PM_MONO : so == S_CHORDS ? PM_CHORD : PM_MPE); sent = so; }
        was = mode; op.steps = g(P_STEPS) > .5f; op.cc_volume = g(P_CC1); op.cc_breath = g(P_CC2); op.cc_bright = g(P_CC3); op.cc_throat = g(P_CC4); op.cc_jaw = g(P_CC5); op.cc_tongue = g(P_CC6); op.cc_hiss = g(P_CC7); float dn = g(P_DRONE), gt = g(P_GATE);
        PnParams p = {.body = g(P_BODY) + atomic_load(&stick[0]), .air = g(P_SPLIT) + .5f * atomic_load(&stick[1]), .source = g(P_SOURCE) + atomic_load(&stick[2]), .kind = g(P_KIND), .drone = dn > 0 ? 440 * powf(2, (dn + 23 - 69) / 12) : 0, .hall = g(P_HALL), .gate = gt * gt * .1f, .freeze = atomic_load(&frozen), .listen = mode == M_FX, .marks = powf(4, 2 * g(P_MARKS) - 1), .per = player[(int)g(P_PLAYER)].per, .dark = g(P_BSCALE) > .5f ? 0 : player[(int)g(P_PLAYER)].dark, .light = g(P_BSCALE) > .5f ? 0 : player[(int)g(P_PLAYER)].light, .hiss = atomic_load(&fx.sib), .mute = atomic_load(&fx.mute) > .5f, .note = mode == M_FX && !atomic_load(&fx.many) ? atomic_load(&fx.note[0]) : 0}; if (mode == M_FX) p.gate = .001f + p.gate;
        p.body = p.body < -1 ? -1 : p.body > 1 ? 1 : p.body; pn_process(s, &p, in, l, r, fp, 512); PnHeard hd = *pn_heard(s);
        if (mode == M_FX) { FxParams f; fx_params(&f); while (atomic_load(&phrase_go) > 0) { atomic_fetch_sub(&phrase_go, 1); pr_next(&fx.pr); } fx_listen(&fx, &f, s, rd); atomic_store(&phrase_is, fx.pr.state); atomic_store(&phrase_s, pr_seconds(&fx.pr));
            hd.n = 0; for (int i = 0; i < PN_VOICES; i++) { hd.hz[i] = hd.level > 0 ? atomic_load(&fx.note[i]) : 0; hd.amp[i] = atomic_load(&fx.vol[i]); hd.n += hd.hz[i] > 0; } }        /* from the quick ears */
        if (sent) pn_shine(s, &p, &hd), pm_tick(&mo, &op, &hd, to_port, 0);
        { float v[64]; static float vol; for (int i = 0; i < PN_VOICES; i++) atomic_store(&h_hz[i], hd.hz[i]); Pm show = {.vol = vol}; pm_values(&show, &hd, v); v[0] = hd.level > 0 ? (20 * log10f(hd.level) + 48) / 42 : 0; v[0] = v[0] < 0 ? 0 : v[0] > 1 ? 1 : v[0]; vol = v[0]; for (int i = 0; i < PM_CCS; i++) atomic_store(&h_val[i], v[i]); atomic_store(&h_sure, hd.sure); for (int i = 0; i < 2; i++) atomic_store(&h_form[i], hd.form[i]); pn_bands(s, v, 64, 80, 8000); for (int i = 0; i < 64; i++) atomic_store(&h_band[i], v[i]); }
        unsigned o = atomic_load(&out_w); for (int i = 0; i < 512; i++) mic_l[(o + i) & 8191] = l[i], mic_r[(o + i) & 8191] = r[i]; for (int k = 0; k < PN_FEEDS; k++) for (int i = 0; i < 512; i++) mic_f[k][(o + i) & 8191] = fd[k][i]; atomic_store(&out_w, o + 512); }
    free(s); return NULL;
}
/* each electronic instrument keeps its own settings. P_H1 to P_HTAIL are a window on those of own_of, which is the one being looked at */
static _Atomic float own[PX_KINDS][5]; static int own_of = -1;
/* ---- the instruments, for either area: what plays them is MIDI, or the notes heard. own: their settings, kept for each */
static PwParams ip[2];
static void inst_params(PwParams *p, int k, const FxParams *f)
{
    const int horn = area() == M_HORN, m = inst_at(k), o = own_at(k); float st[4]; for (int i = 0; i < 4; i++) st[i] = horn ? atomic_load(&stick[i]) : 0;
    *p = (PwParams){.model = m < 0 ? 0 : m, .bright = gl(P_BRIGHT) + .4f * st[1], .air = gl(P_AIRN), .growl = gl(P_GROWL) + (st[3] > 0 ? st[3] : 0), .vibrato = gl(P_VIB) + (st[2] > 0 ? st[2] : 0), .space = gl(P_SPACE), .bend_range = g(P_BEND), .mono = horn && g(P_SLUR) > .5f, .level = gl(k ? P_LEVEL2 : P_LEVEL), .glide = g(P_HGLIDE) > 0 ? py_slide(g(P_HGLIDE)) : 0, .onlyslur = g(P_HONLY) > .5f, .rub = gl(P_HRUB)};
    if (o >= 0) { for (int i = 0; i < 4; i++) { float x = atomic_load(&own[o][i]) + lfo_on(P_N + 5 * k + i); p->own[i] = x < 0 ? 0 : x > 1 ? 1 : x; } p->own[0] += k ? 0 : .5f * st[0]; { float x = atomic_load(&own[o][4]) + lfo_on(P_N + 5 * k + 4); p->tail = x < 0 ? 0 : x > 1 ? 1 : x; } } p->synth = f->Y; p->synth.voices = m == PW_SOLO ? 1 : g(P_YVOICES);
}
static void inst_play(int k, const float *hz, const float *vol, int notes, float loud, float bright, unsigned hit, float *l, float *r, int n) { PwParams *p = &ip[k]; p->hz = hz; p->vol = vol; p->notes = notes; p->loud = loud; p->tilt = bright; p->hit = hit; pw_process(&syn[k], p, l, r, n); }
/* the MPE area: engines A and B, both played by the controller, and what they do to each other. x: the mic, for the waveforms and the routing that use it */
static void horns(const float *x, float *l, float *r, int n)
{
    static float fol; FxParams f; fx_params(&f); const int b = place_at(1), rt = routed(); float *h = syn[0].heard; h = syn[1].heard[0] > h[0] ? syn[1].heard : h; { float to = h[0] * 2 * g(P_FSENS), t = to > fol ? py_rise(g(P_FUP)) : fx_slow(g(P_FDOWN)); fol += (to - fol) * (t > 0 ? 1 - expf(-3.f * n / (48000 * t)) : 1); if (fol > 1) fol = 1; }
    atomic_store(&fx.loud, .5f * h[0] * h[0]); atomic_store(&fx.bright, h[1]); atomic_store(&fx.follow, fol); if (h[2] > 20) atomic_store(&fx.last, h[2]); { float t = atomic_load(&fx.slow) + f.wave * n / 48000; atomic_store(&fx.slow, t - floorf(t)); }       /* what can move a setting */
    for (int k = 0; k < 2; k++) ip[k].synth = f.Y, ip[k].synth.voices = ip[k].model == PW_SOLO ? 1 : g(P_YVOICES), ip[k].synth.follow = fol;
    for (int i = 0; i < n; i += 64) { int c = n - i < 64 ? n - i : 64, now = fx_now(&fx, rt), into = now == FR_A_IN_B ? 1 : now == FR_B_IN_A ? 0 : -1; static float E[2][2][64], in[64]; memset(E, 0, sizeof E);
        for (int q = 0; q < 2; q++) { int k = into == 0 ? 1 - q : q, gr = k && (b == FL_GRAINS || b == FL_OCT || b == FL_FILT || is_wash(b)); if (!gr && inst_at(k) < 0) continue; const float *y = x + i; if (gr || into == k) { for (int j = 0; j < c; j++) in[j] = .5f * (E[1 - k][0][j] + E[1 - k][1][j]); y = in; }
            if (gr && b == FL_FILT) { static unsigned was; float v = gm(P_FILT); memcpy(E[1], E[0], sizeof E[1]); pl_process(&fx.pl, &f.V, NULL, syn[0].heard[0], syn[0].heard[2], syn[0].heard[0] > .02f, syn[0].struck != was, E[1][0], E[1][1], c); was = syn[0].struck; for (int j = 0; j < c; j++) E[1][0][j] *= v, E[1][1][j] *= v; }
            else if (gr && is_wash(b)) { static unsigned was; const int w = b - FL_WASH; WaParams wp = f.wp[w]; wp.pos += wp.inc * i; wp.light = f.light; wa_process(&fx.wa, w, &wp, f.wash[w], y, syn[0].heard[0] > .02f ? syn[0].heard[2] : 0, syn[0].struck != was, 0, E[k][0], E[k][1], c); was = syn[0].struck; }
            else if (gr && b == FL_OCT) { float v = gm(P_OCT); po_process(&fx.po, &f.O, y, E[k][0], c); for (int j = 0; j < c; j++) E[k][1][j] = E[k][0][j] *= v; } else if (gr) { f.G.amount = gm(P_TEX); f.G.hold = 0; PgParams G = f.G; if (f.light && G.dense > (f.light > 1 ? .6f : .75f)) G.dense = f.light > 1 ? .6f : .75f; if (G.tick >= 0) G.tick = G.tick >= i && G.tick < i + c ? G.tick - i : -1; pg_process(&fx.pg, &G, y, E[k][0], E[k][1], c); } else { ip[k].in = y; int w = ip[k].synth.wave; if (into == k) ip[k].synth.wave = PY_THRU; pw_process(&syn[k], &ip[k], E[k][0], E[k][1], c); ip[k].synth.wave = w; } }
        fx_join(&fx, &f, rt, x + i, E[0], E[1], l + i, r + i, c); }
}
static void process(const float *in, float *out, int n, int have, void *ud)
{
    (void)ud; static int first = 1; if (first) ftz(), first = 0; if (n > 4096) n = 4096; uint64_t t0 = perf_audio_begin(n); struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); static float l[4096], r[4096]; memset(l, 0, n * 4); memset(r, 0, n * 4);
    int mode = g(P_MODE); static int was = -1; if (mode != was) { pw_off(&syn[0]); pw_off(&syn[1]); fx_quiet(&fx); was = mode; }
    static int dm;             /* the port that played the last note */
    lfos(n); FxParams f; if (mode == M_MIC) f = (FxParams){.ready = g(P_SREADY), .gate = .001f + g(P_GATE) * g(P_GATE) * .1f}; else { fx_params(&f); for (int k = 0; k < 2; k++) { inst_params(&ip[k], k, &f); ip[k].mpe = how(dm); if (mode == M_HORN) pt_get(g(P_TUNE), g(P_KEY), ip[k].tune); } }       /* from the mic the pitch is the player's own */
    if (atomic_load(&panic_) & 1) { atomic_fetch_and(&panic_, ~1); pw_off(&syn[0]); pw_off(&syn[1]); fx_quiet(&fx); }
    { unsigned a = atomic_load(&ev_r), b = atomic_load(&ev_w); for (; a != b; a++) if (mode == M_HORN) { int d = evq[a & 511].dm; const uint8_t *m = evq[a & 511].b; int h = how(d), play = (m[0] & 0xf0) == 0x90 && m[2]; if (play) dm = d; for (int k = 0; k < 2; k++) if (inst_at(k) >= 0) { int w = ip[k].mpe; ip[k].mpe = h; pw_midi(&syn[k], &ip[k], m, evq[a & 511].n); if (!play) ip[k].mpe = w; } } atomic_store(&ev_r, a); }
    static int slot; float pk = 0, po = 0, dry = mode == M_MIC ? g(P_DRY) : 0; static float x1[4096], trim = 1; unsigned w = atomic_load(&in_w); for (int i = 0; i < n; i++) { trim += (powf(10, g(P_TRIM) / 20) - trim) * (n > 480 ? 1 : n / 480.f) * (i == 0); float x = have ? .5f * (in[2 * i] + in[2 * i + 1]) * trim : 0; x1[i] = x; } tp_run(&tape, x1, n); { const FlexSet z = {.time = gm(P_ZTIME), .pitch = gm(P_ZPITCH), .formant = gm(P_ZFORM), .kind = g(P_ZKIND), .beats = g(P_ZBEATS), .beat = beat_now, .bpm = beat_bpm, .follows = beat_on, .no = atomic_load(&tape.takes)}; flex_run(&flex, &z, x1, n, atomic_load(&tape.state) == TP_PLAY, &tape.at); } for (int i = 0; i < n; i++) { float x = x1[i]; mic_in[(w + i) & 8191] = x; if (fabsf(x) > pk) pk = fabsf(x); if (mode) l[i] += x * dry, r[i] += x * dry; } atomic_store(&in_w, w + n);
    if (mode == M_HORN) horns(x1, l, r, n);
    slot += n; while (slot >= 512) slot -= 512, sem_post(&go);
    memset(feed_now, 0, sizeof feed_now); if (mode == M_MIC) for (int i = 0; i < n; i += 64) fx_hiss(&fx, &f, x1 + i, NULL, n - i < 64 ? n - i : 64);
    if (mode == M_FX) { f.inst = inst_play; f.struck = atomic_exchange(&play_hit, 0); float *const fd[FX_FEEDS] = {feed_now[PN_BREATH], feed_now[PN_TONE], feed_now[PN_REPL], feed_now[PN_DRY]}; atomic_store(&fx.at, w); fx_play(&fx, &f, x1, l, r, fd, n);       /* outputs 3 to 6: resynthesis, synth, vocoder, the sound itself */
        for (int i = 0; i < n; i++) { float a = fabsf(l[i]), b = fabsf(r[i]); if (a > .7f) l[i] = copysignf(.7f + .3f * tanhf((a - .7f) / .3f), l[i]); if (b > .7f) r[i] = copysignf(.7f + .3f * tanhf((b - .7f) / .3f), r[i]); } }
    static int primed; if (mode == M_MIC) { unsigned o = atomic_load(&out_w); int wait = o - out_r;       /* one piece kept in hand: the worker has a whole piece's time */
        if (wait > 512 * 6) out_r = o - 512 - n, wait = 512 + n;
        if (!primed) primed = wait >= 512 + n; else if (wait < n) primed = 0, atomic_fetch_add(&late, 1);
        if (primed) { for (int i = 0; i < n; i++) { unsigned q = (out_r + i) & 8191; l[i] += mic_l[q], r[i] += mic_r[q]; for (int k = 0; k < PN_FEEDS; k++) feed_now[k][i] = mic_f[k][q]; } out_r += n; } }
    else out_r = atomic_load(&out_w), primed = 0;
    for (int i = 0; i < n; i++) { out[2 * i] = l[i] > 1 ? 1 : l[i] < -1 ? -1 : l[i]; out[2 * i + 1] = r[i] > 1 ? 1 : r[i] < -1 ? -1 : r[i]; if (fabsf(l[i]) > po) po = fabsf(l[i]); }
    float a = atomic_load(&m_in), b = atomic_load(&m_out); atomic_store(&m_in, pk > a ? pk : a * .97f); atomic_store(&m_out, po > b ? po : b * .97f); perf_audio_end(t0);
    { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); double used = (t.tv_sec - ts.tv_sec) + (t.tv_nsec - ts.tv_nsec) * 1e-9; float x = (float)(used * 48000 / n), y = atomic_load(&m_load); { static float some; static int calm_; some += (x - some) * (n < 9600 ? n / 9600.f : 1); int now = atomic_load(&light), to = some > .66f ? 2 : some > .5f ? 1 : 0; calm_ = some < .33f ? calm_ + n : 0; if (to > now) atomic_store(&light, to); else if (now && calm_ > 48000 * 4) atomic_store(&light, now - 1), calm_ = 0; } atomic_store(&m_load, x > y ? x : y + (x - y) * .004f); }
}
/* every channel of the interface: 1-2 the mix, then a mono feed each for pedals. Taken apart: 3 breath, 4 tone, 5 the replacement, 6 the mic as it came (in time with the rest) */
static float *sound; static long sound_n;       /* PN_SOUND: tests, a recording in place of the mic */
static atomic_int in_pair, out_pair;            /* chosen in the audio pop-up: the mic's two channels, and where the mix starts */
static void process_mc(const float *in, int ic, float *out, int oc, int n, int have, void *ud)
{
    int ip = 2 * atomic_load(&in_pair), op = 2 * atomic_load(&out_pair); if (ip >= ic) ip = 0; if (op >= oc) op = 0;
    static float a[8192], b[8192]; if (n > 4096) n = 4096; for (int i = 0; i < n; i++) a[2 * i] = have && ic > 0 ? in[i * ic + ip] : 0, a[2 * i + 1] = have && ip + 1 < ic ? in[i * ic + ip + 1] : a[2 * i];
    if (sound) { static long at; for (int i = 0; i < n; i++) a[2 * i] = a[2 * i + 1] = sound[at++ % sound_n]; have = 1; }
    process(a, b, n, have, ud); static const int src[4] = {PN_BREATH, PN_TONE, PN_REPL, PN_DRY}; int fe = g(P_FEEDS) > .5f;
    for (int i = 0; i < n; i++) for (int c = 0; c < oc; c++) { float x = oc == 1 ? .5f * (b[2 * i] + b[2 * i + 1]) : c < 2 ? b[2 * i + c] : c < 6 && fe ? feed_now[src[c - 2]][i] : 0; out[i * oc + (c + op) % oc] = x > 1 ? 1 : x < -1 ? -1 : x; }
}
static void opened(int f, const char *d) { perf_audio_open(48000, f, d); }
/* the interface: gone from USB, or back; and what the kernel has to say about it, for the log */
static char usb_name[64]; static int usb_gone;
static void kernel_says(void)
{
    static char b[1 << 16]; int n = klogctl(3, b, sizeof b - 1), k = 0; char *l[40]; static const char *const of[] = {"usb", "hci", "snd", "current", "vbus", "axp", "otg", "typec", "type-c", "charg"}; if (n <= 0) { perf_log("KERNEL", "its messages can't be read"); return; } b[n] = 0;
    for (char *p = strtok(b, "\n"); p; p = strtok(NULL, "\n")) for (int i = 0; i < 10; i++) if (strcasestr(p, of[i])) { l[k++ % 40] = p; break; }
    for (int i = k > 40 ? k - 40 : 0; i < k; i++) perf_log("KERNEL", "%.180s", l[i % 40]);
}
/* where each USB sound card is plugged in: "1-1" is a port of the Brick's own, "1-1.2" one of a hub in it */
static void usb_where(void)
{
    for (int c = 0; c < 8; c++) {
        char p[64], at[PATH_MAX], q[PATH_MAX + 32], v[3][24] = {"?", "?", "?"}; static const char *const f[3] = {"speed", "bMaxPower", "bmAttributes"}; snprintf(p, sizeof p, "/sys/class/sound/card%d/device", c); if (!realpath(p, at) || !strstr(at, "/usb")) continue;
        char *e = strrchr(at, '/'); if (e && strchr(e, ':')) *e = 0; e = strrchr(at, '/'); if (!e) continue;
        for (int i = 0; i < 3; i++) { snprintf(q, sizeof q, "%s/%s", at, f[i]); FILE *h = fopen(q, "r"); if (h) { if (fscanf(h, "%23s", v[i]) != 1) strcpy(v[i], "?"); fclose(h); } }
        perf_log("USB", "card %d is at %s (%s), %s Mbit/s, asks for %s, attributes %s", c, e + 1, strchr(e, '.') ? "through a hub" : "straight into the Brick", v[0], v[1], v[2]);
    }
}
static int usb_watch(const char *key, const char *name, int aut)      /* 1: it has just gone, 2: it is back, 3: there for the first time */
{
    if (key[0]) { int was = usb_gone, first = !usb_name[0]; usb_gone = 0; snprintf(usb_name, sizeof usb_name, "%.*s", (int)strcspn(name, ","), name); return was ? 2 : first ? 3 : 0; }
    if (!usb_name[0] || usb_gone) return 0; if (!aut) { usb_name[0] = 0; return 0; }         /* another one was chosen */
    usb_gone = 1; return 1;
}
/* ------------------------------------------------------------ screen (as Switchboard's) */
static SDL_Window *win; static SDL_Renderer *ren; static SDL_Texture *tex; static uint32_t fb[W * H]; static int reset;
static void make_screen(int r) { if (tex) SDL_DestroyTexture(tex), tex = NULL; if (r) { if (ren) SDL_DestroyRenderer(ren); ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED); if (!ren) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE); } SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1"); tex = ren ? SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, W, H) : NULL; if (tex) SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_NONE); }
static void wake(void) { const char *c = getenv("SK_SCREEN_WAKE"); if (!c || !*c) return; pid_t p = fork(); if (!p) { if (!fork()) { execl("/bin/sh", "sh", c, (char *)NULL); _exit(127); } _exit(0); } if (p > 0) waitpid(p, NULL, 0); }
/* only what was drawn again goes to the screen: rows y0 to y1. Nothing: the screen is left as it is, but for once a second */
static int all = 1, up0, up1; static void touched(int a, int b) { if (up1 <= up0) up0 = a, up1 = b; else { if (a < up0) up0 = a; if (b > up1) up1 = b; } }
static void present(void) { static int f, idle; if (reset) make_screen(reset == 2), reset = 0, all = 1; if (all) up0 = 0, up1 = H; if (up1 <= up0 && f > 120 && ++idle < 50) return; idle = 0; all = 0; for (int i = W * up0; i < W * up1; i++) fb[i] |= 0xff000000u; SDL_Rect r = {0, up0, W, up1 - up0}; int bad = !tex || (up1 > up0 && SDL_UpdateTexture(tex, &r, fb + W * up0, W * 4) < 0); up0 = up1 = 0; if (ren) { SDL_RenderClear(ren); if (tex) bad |= SDL_RenderCopy(ren, tex, NULL, NULL) < 0; SDL_RenderPresent(ren); } if (bad && f % 60 == 59) make_screen(1), all = 1; if (++f == 10) wake(); if (f == 85 && getenv("SK_SCREEN_WAKE")) make_screen(1), all = 1; }
#define BG 0x12181b
#define PAN 0x1d272b
#define INK 0xe6ecea
#define DIM 0x86969a
#define ACC 0x64c8b4
#define HOT 0xf08c5a
#define OF_B 0xb7a2f5         /* what is engine B's */
static void txt(int x, int y, const char *s, uint32_t c) { gfx_text(x, y, s, c, FONT_SMALL); }
/* what each area shows, a page at a time */
typedef struct { const char *name; int16_t row[24]; } Page;
#define END -1
#define CELLS 7              /* upright sliders in a row */
#define PAGE_Y 46            /* where a page starts, under the narrow top */
#define TILES (tiles_n > 12 ? 7 : 6)              /* icons in a row */
static int tiles_n;
#define MIDI_ROWS {P_OUT, P_PORT, P_STEPS, P_CC1, P_CC2, P_CC3, P_CC4, P_CC5, P_CC6, P_CC7, END}
/* the engines' pages, the same in both areas */
#define ROUTING_ {"ROUTING", {P_ROUTE, P_BALANCE, P_XDEPTH, P_XTONE, P_XPLAIN, END}}
#define OSC_ {"OSC", {P_YWAVE, P_MORPH, P_FM, P_RATIO, P_FEEDBACK, P_YSHAPE, P_FOLD, P_SYM, P_KEEP, P_YOCT, P_YWAVE2, P_YSTEP2, P_YMIX2, P_YVOICES, END}}
#define FILTER_ {"FILTER", {P_YDIRT, P_YDRIVE, P_YFILT, P_YCUT, P_YRES, P_YLOUD, P_YBRIGHT, P_GATED, P_YATT, P_YREL, P_WAVE, END}}
#define ENV_ {"ENV", {P_FENV, P_EATT, P_FDECAY, P_ESUS, P_EREL, P_FOPEN, P_FSENS, P_FUP, P_FDOWN, END}}
#define GRAINS_ {"GRAINS", {P_TSIZE, P_TDENS, P_TSYNC, P_TFADE, P_TWIDE, P_TREACH, P_TPITCH, P_TSEMI, P_TOCT, P_TSCAT, P_TSUB1, P_TSUB2, P_TSUB3, END}}
#define TONE_ {"TONE", {P_BRIGHT, P_AIRN, P_GROWL, P_VIB, P_SPACE, END}}
#define OWN_ROWS {P_H1, P_H2, P_H3, P_H4, P_HTAIL, P_HRUB, END}
#define OCTAVES_ {"OCTAVES", {P_O1, P_O2, P_O3, P_OTONE, P_OS1, P_OL1, P_OS2, P_OL2, P_OGLIDE, END}}
#define LFO_ {"LFOS", {P_LFO, P_LTO, P_LAMT, P_LSHAPE, P_LSPEED, P_LSYNC, P_LPHASE, P_TEMPO, END}}
#define VCF_ {"VCF", {P_KMODEL, P_KSHAPE, P_KCUT, P_KRES, P_KDRIVE, P_KTRACK, P_KFOL, P_KFUP, P_KFDOWN, P_KENV, P_KATT, P_KDEC, P_KSUS, P_KREL, END}}
#define DRIVE_ {"DRIVE", {P_VKIND, P_VAFTER, P_KDRIVE, P_VTONE, P_VLEVEL, END}}
#define SUSTAIN_ {"SUSTAIN", {P_ULEN, P_UBLOOM, P_UDARK, P_UOCT, P_UWIDE, END}}
#define STRINGS_ {"STRINGS", {P_GLEN, P_GTUNE, P_KEY, P_NOTES, P_GLOW, P_GDARK, P_GBUZZ, P_GWIDE, END}}
#define SMEAR_ {"SMEAR", {P_MSLOW, P_MBLUR, P_MLEN, P_MDARK, P_MWIDE, END}}
#define DRONE_ {"DRONE", {P_NCATCH, P_NFADE, P_NDARK, P_NOCT, P_NSWAY, P_NWIDE, END}}
#define SHRED_ {"SHRED", {P_CSTEP, P_CMUCH, P_CBACK, P_CAGAIN, P_CJUMP, P_CGATE, P_CWIDE, P_TEMPO, END}}
#define FLEX_ {"FLEX", {P_ZTIME, P_ZPITCH, P_ZFORM, P_ZBEATS, P_ZKIND, P_TEMPO, END}}
#define WASHES_ P_WSUS, P_WSTR, P_WSME, P_WDRO, P_WCUT
#define PAGES 24
static const Page pages[3][PAGES] = {
    {{"ENGINES", {P_MODEL, P_MODEL2, P_LEVEL, P_LEVEL2, P_TEX, P_OCT, P_FILT, WASHES_, END}}, ROUTING_, {"A", OWN_ROWS}, {"B", OWN_ROWS}, TONE_, {"PLAYING", {P_SLUR, P_HGLIDE, P_HONLY, P_BEND, END}}, OSC_, FILTER_, ENV_, GRAINS_, OCTAVES_, VCF_, DRIVE_, SUSTAIN_, STRINGS_, SMEAR_, DRONE_, SHRED_, LFO_, {"SCALE", {P_KEY, P_NOTES, P_TUNE, END}}, {"MIDI", {P_MPE, P_OUT, P_PORT, END}}},
    {{"SOUND", {P_MODE, P_BODY, P_SPLIT, P_SOURCE, P_KIND, P_DRONE, P_HALL, END}}, FLEX_, {"MIDI", MIDI_ROWS}, {"SETUP", {P_CAL, P_TRIM, P_GATE, P_MARKS, P_SREADY, P_BSCALE, P_SAVED, P_KEEPS, P_DRY, P_FEEDS, END}}},
    {{"MIX", {P_MODE, P_SOUND, P_ENGINE, P_ENGINE2, P_OWN, P_RESYN, P_SYNTH, P_VOC, P_TEX, P_OCT, P_FILT, WASHES_, P_LEVEL, P_LEVEL2, END}}, ROUTING_, {"A", OWN_ROWS}, {"B", OWN_ROWS}, TONE_, {"NOTES", {P_FROM, P_PLAYER, P_CHORDS, P_YGLIDE, P_ONLYSLUR, P_LEGATO, P_DRONE, P_HARMONY, P_ARP, P_ORDER, P_KEY, P_NOTES, P_TUNE, END}}, {"VOICE", {P_BSCALE, P_SREADY, P_SSOFT, P_SVOC, P_SSYN, END}}, {"RESYNTH", {P_RPITCH, P_RFORM, P_RHARM, P_RSUB, P_RSUB2, P_RSUB3, P_RSPREAD, P_RBLUR, P_RDETAIL, P_RBREATH, P_RSPEED, P_RPULL, END}},
     OSC_, FILTER_, ENV_, GRAINS_, OCTAVES_, VCF_, DRIVE_, SUSTAIN_, STRINGS_, SMEAR_, DRONE_, SHRED_, FLEX_, LFO_, {"MIDI", MIDI_ROWS}, {"SETUP", {P_CAL, P_TRIM, P_GATE, P_SENSE, P_STEADY, P_MARKS, P_LOW, P_HIGH, P_SAVED, P_KEEPS, P_PHRASE, P_FEEDS, P_MPE, P_BEND, END}}}};
/* the phrases kept, as files in phrases/: the sound as it came in, and beside it the settings it was played with */
static char (*phr)[64]; static int nphr; static atomic_int phr_busy, phr_done; static char phr_name[64];
static int by_name(const void *a, const void *b) { return strcasecmp(a, b); }
static void phr_scan(void)
{
    if (!phr) phr = malloc(SAVED * sizeof *phr); nphr = 0; DIR *d = phr ? opendir("phrases") : NULL; if (!d) return;
    for (struct dirent *e; (e = readdir(d)) && nphr < SAVED;) { int l = strlen(e->d_name); if (l > 4 && l < 64 && e->d_name[0] != '.' && !strcasecmp(e->d_name + l - 4, ".wav")) strcpy(phr[nphr++], e->d_name); }
    closedir(d); qsort(phr, nphr, sizeof *phr, by_name);
}
/* the resynthesis can keep a phrase as partials, to slow it down or turn it round; else it is the sound that is kept, and every engine hears it */
static int lev(int layer);
static int by_partials(void) { return (int)g(P_MODE) == M_FX && g(P_PHRASE) > .5f && lev(P_RESYN); }
static void own_take(int m) { if (m == own_of) return; own_of = m; if (m >= 0) for (int i = 0; i < 5; i++) atomic_store(&val[P_H1 + i], atomic_load(&own[m][i])); }
static int calm;                 /* no button for a while: half as many turns of the loop, the meters as often as ever */
/* where an LFO can go: what is on the pages that are there now, in their order. 0: nowhere */
static int movable(int i); static int has(int m, int i); static int l_ids[200], l_ids_n;
static void l_list(void);
static int l_place(int id) { for (int i = 1; i < l_ids_n; i++) if (l_ids[i] == id) return i; return 0; }
static void lfo_take(void) { int n = (int)g(P_LFO) - 1; l_list(); atomic_store(&val[P_LTO], l_place(atomic_load(&lfo[n].to))); for (int i = 0; i < 5; i++) atomic_store(&val[P_LAMT + i], atomic_load(&lfo[n].f[i])); }
static void lfo_usual(void) { for (int n = 0; n < LFOS; n++) { atomic_store(&lfo[n].to, -1); for (int i = 0; i < 5; i++) atomic_store(&lfo[n].f[i], par[P_LAMT + i].def); } }
static int page[3], curs[3][PAGES], last_mic = M_FX, tiles[3] = {1, 1, 1}, heads[3];        /* tiles: the pages as icons, before one is opened. heads: the arrows are on the pages' names, not on a slider */
/* the page as it is now: a wind instrument has none of the electronic ones' settings, and those not all of them */
static const Page *here(void)
{
    static Page p; int m = area(), n = 0; const Page *q = &pages[m][page[m]]; if (m != M_MIC && !page[m]) { p.name = q->name; for (int i = 0; q->row[i] != END; i++) { int k = q->row[i]; if ((((k >= P_RESYN && k <= P_TEX) || k == P_OCT || k == P_FILT || (k >= P_WSUS && k <= P_WCUT)) && !runs(k)) || (k == P_LEVEL && inst_at(0) < 0) || (k == P_LEVEL2 && inst_at(1) < 0)) continue; p.row[n++] = k; } p.row[n] = END; if (curs[m][0] >= n) curs[m][0] = n - 1; return &p; }        /* the levels of what isn't there are left out */
    if (!strcmp(q->name, "LFOS")) lfo_take(); if (q->name[1]) return q; own_take(own_at(q->name[0] - 'A')); int x = own_of;
    p.name = q->name; for (int i = 0; q->row[i] != END; i++) { int k = q->row[i]; if (k <= P_H4 && (x < 0 || !px_kind[x].set[k - P_H1].name)) continue; p.row[n++] = k; } p.row[n] = END; if (curs[m][page[m]] >= n) curs[m][page[m]] = n - 1; return &p;
}
static int in_use(int k); static const char *title(int k);
static int wash_page(const char *n) { static const char *const p[WA_KINDS] = {"SUSTAIN", "STRINGS", "SMEAR", "DRONE", "SHRED"}; for (int i = 0; i < WA_KINDS; i++) if (!strcmp(n, p[i])) return i; return -1; }
static int has(int m, int i)           /* the pages of engines that aren't running are left out */
{
    const char *n = i < PAGES ? pages[m][i].name : NULL; if (!n) return 0; if (m == M_MIC) return 1; const int fx_ = m == M_FX, synth = runs(P_SYNTH);
    if (!n[1]) return own_at(n[0] - 'A') >= 0; if (!strcmp(n, "TONE")) return inst_at(0) >= 0 || inst_at(1) >= 0; if (!strcmp(n, "ROUTING")) return g(fx_ ? P_ENGINE2 : P_MODEL2) > 0; if (!strcmp(n, "RESYNTH")) return runs(P_RESYN); if (!strcmp(n, "GRAINS")) return runs(P_TEX); if (!strcmp(n, "OCTAVES")) return runs(P_OCT); { int w = wash_page(n); if (w >= 0) return runs(P_WSUS + w); } if (!strcmp(n, "VCF") || !strcmp(n, "DRIVE")) return runs(P_FILT); if (!strcmp(n, "OSC")) return synth || (fx_ && runs(P_VOC)); if (!strcmp(n, "FILTER")) return synth; if (!strcmp(n, "ENV")) return synth || (fx_ && !(inst_at(0) >= 0 && (inst_at(1) >= 0 || !engine(1)))); return 1;
}
static void l_list(void)
{
    int m = area(); l_ids_n = 1; l_ids[0] = -1; if (m == M_MIC) return;
    for (int p = 0; p < PAGES; p++) { if (!has(m, p) || !strcmp(pages[m][p].name, "LFOS")) continue; const char *nm = pages[m][p].name; int e = nm[1] ? -1 : nm[0] - 'A';
        for (int i = 0; pages[m][p].row[i] != END && l_ids_n < 200; i++) { int k = pages[m][p].row[i], id = -1; if (e >= 0) { if (k <= P_HTAIL && (k == P_HTAIL || px_kind[own_at(e)].set[k - P_H1].name)) id = P_N + 5 * e + k - P_H1; } else if (((movable(k) && k >= P_OWN) || (k >= P_BRIGHT && k <= P_SPACE) || k == P_LEVEL || k == P_LEVEL2) && in_use(k)) id = k; if (id >= 0 && !l_place(id)) l_ids[l_ids_n++] = id; } }
}
/* the name of where an LFO goes */
static const char *l_goes(int id) { static char t[60]; if (id < 0) return "nowhere yet"; if (id < P_N) return title(id); id -= P_N; int o = own_at(id / 5); if (o < 0) return "not there now"; snprintf(t, sizeof t, "%s: %s", px_kind[o].name, id % 5 < 4 ? px_kind[o].set[id % 5].name ? px_kind[o].set[id % 5].name : "-" : "Tail"); return t; }
static const char *pname(int m, int i) { const char *n = pages[m][i].name; return n[1] ? n : px_kind[own_at(n[0] - 'A') < 0 ? 0 : own_at(n[0] - 'A')].name; }
/* is this page there for engine B alone? */
static int is_b(int m, int i)
{
    const char *n = pages[m][i].name; int a = place_at(0), b = place_at(1); if (m == M_MIC || !b) return 0; if (!n[1]) return n[0] == 'B'; int w = wash_page(n) >= 0 ? FL_WASH + wash_page(n) : !strcmp(n, "RESYNTH") ? FL_RESYN : !strcmp(n, "GRAINS") ? FL_GRAINS : !strcmp(n, "OCTAVES") ? FL_OCT : !strcmp(n, "VCF") || !strcmp(n, "DRIVE") ? FL_FILT : !strcmp(n, "FILTER") || !strcmp(n, "ENV") || !strcmp(n, "OSC") ? FL_SYNTH : -1; if (w < 0) return 0;
    if (!strcmp(n, "OSC") && a != FL_SYNTH && b == FL_VOC) return a != FL_VOC; return b == w && a != w && !(!strcmp(n, "OSC") && a == FL_VOC);
}
static int rows(const Page *p) { int n = 0; while (p->row[n] != END) n++; return n; }
static char note[96]; static Uint32 note_t; static void say(const char *s) { snprintf(note, sizeof note, "%s", s); note_t = SDL_GetTicks(); }
static void nname(float hz, char *o) { static const char *const nn[] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"}; float n = 69 + 12 * log2f(hz / 440); int k = lrintf(n); sprintf(o, "%s%d %+d", nn[((k % 12) + 12) % 12], k / 12 - 1, (int)lrintf((n - k) * 100)); }
static void meter(int x, int y, const char *s, float v, uint32_t c) { txt(x, y, s, DIM); gfx_fill(x + 70, y + 3, 200, 12, PAN); v = v < 1e-4f ? 0 : 1 + 20 * log10f(v) / 54; gfx_fill(x + 70, y + 3, (int)(200 * (v < 0 ? 0 : v > 1 ? 1 : v)), 12, v > .97f ? HOT : c); }
/* the calibration: quiet, loud, and the lowest and highest note, a few seconds each */
enum { CAL_OFF, CAL_QUIET, CAL_LOUD, CAL_NOTES, CAL_DONE }; static int cal; static Uint32 cal_t;
static const char *cal_says(void)
{
    static char t[40]; static const char *const s[] = {"A starts it", "quiet, please", "play your loudest", "lowest, then highest", "done: A for again"}; static const int len[] = {0, 4, 5, 9, 0};
    if (len[cal]) snprintf(t, sizeof t, "%s: %d", s[cal], len[cal] - (int)((SDL_GetTicks() - cal_t) / 1000)); else snprintf(t, sizeof t, "%s", s[cal]); return t;
}
static void say_time(char *o, float t) { sprintf(o, t < .00995f ? "%.1f ms" : t < .9995f ? "%.0f ms" : "%.1f s", t < .9995f ? t * 1000 : t); }
static void shown(int i, char *o)
{
    float v = g(i); static const char *const keys[] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"}; static const char *const kinds[] = {"bowed strings", "reed", "glass"}, *const froms[] = {"what it hears", "MIDI", "a drone"}, *const gps[] = {"as heard", "octave down", "a fifth up", "octave up", "all of these"};
    switch (i) { case P_MODE: strcpy(o, modes[(int)v]); break; case P_FROM: strcpy(o, froms[(int)v]); break; case P_YWAVE: case P_YWAVE2: strcpy(o, py_waves[(int)v]); break; case P_YFILT: strcpy(o, py_filters[(int)v]); break; case P_YDIRT: strcpy(o, py_dirts[(int)v]); break; case P_HARMONY: strcpy(o, fx_harmonies[(int)v]); break; case P_ORDER: strcpy(o, fx_arps[(int)v]); break; case P_ARP: if (v <= 0) strcpy(o, "together"); else sprintf(o, "%.2f a second", v); break; case P_ENGINE: case P_ENGINE2: strcpy(o, ename(v)); break; case P_VKIND: strcpy(o, pl_drives[(int)v]); break; case P_VAFTER: strcpy(o, v > .5f ? "after the filter" : "before the filter"); break; case P_VLEVEL: sprintf(o, "%+d dB", (int)v); break; case P_KMODEL: strcpy(o, pl_models[(int)v]); break; case P_KSHAPE: strcpy(o, pl_shapes[pl_shape(g(P_KMODEL), v)]); break; case P_KCUT: { float h = pl_hz(g(P_KMODEL), v); if (h < 99.5f) sprintf(o, "%.3g Hz", h); else if (h < 999.5f) sprintf(o, "%.0f Hz", h); else sprintf(o, "%.1f kHz", h / 1000); break; } case P_MODEL2: strcpy(o, v < 1 ? "none" : v > PW_ALL + 3 ? washes[(int)v - PW_ALL - 4] : v > PW_ALL + 2 ? "filter" : v > PW_ALL + 1 ? "octaves of A" : v > PW_ALL ? "grains of A" : pw_name(v - 1)); break; case P_SOUND: strcpy(o, sounds[(int)v].name); break; case P_RATIO: sprintf(o, "%.4g : 1", ratios[(int)v]); break; case P_WAVE: if (v >= 1) sprintf(o, "%.1f a second", v); else sprintf(o, "%.0f s long", 1 / v); break; case P_TPITCH: strcpy(o, gps[(int)v]); break; case P_ROUTE: strcpy(o, fx_routes[place_at(0) == FL_FILT || place_at(1) == FL_FILT ? routed() : (int)v]); break; case P_RPITCH: case P_RFORM: case P_YSTEP2: sprintf(o, "%+d semitones", (int)v); break;
    case P_LFO: sprintf(o, "%d of 8", (int)v); break; case P_LTO: snprintf(o, 40, "%.33s", l_goes(atomic_load(&lfo[(int)g(P_LFO) - 1].to))); break; case P_LSPEED: if (l_hz(v) >= 1) sprintf(o, "%.1f a second", l_hz(v)); else sprintf(o, "%.1f s long", 1 / l_hz(v)); break; case P_LSYNC: case P_TSYNC: strcpy(o, l_name[(int)v]); break; case P_LSHAPE: { static const char *const w[] = {"sine", "triangle", "ramp up", "ramp down", "square", "random steps", "random, smooth"}; strcpy(o, w[(int)v]); break; } case P_TEMPO: if (fabsf(atomic_load(&tempo_now) - v) > .05f && atomic_load(&tempo_now) > 0) sprintf(o, "%.1f, MIDI clock", atomic_load(&tempo_now)); else sprintf(o, "%d", (int)v); break;
    case P_CAL: strcpy(o, cal_says()); break; case P_TRIM: sprintf(o, "%+d dB", (int)v); break; case P_LOW: case P_HIGH: if (v < 1) strcpy(o, "as You play"); else nname(440 * powf(2, (v - 69) / 12), o), *strchr(o, ' ') = 0; break; case P_STEADY: { static const char *const st[] = {"quickest", "usual", "steady", "steadier", "steadiest"}; strcpy(o, st[(int)v]); break; }
    case P_BALANCE: if (fabsf(v) < .004f) strcpy(o, "even"); else if (fabsf(v) > .996f) sprintf(o, "only %c", v < 0 ? 'A' : 'B'); else sprintf(o, "%c, %.0f%% less %c", v < 0 ? 'A' : 'B', fabsf(v) * 100, v < 0 ? 'B' : 'A'); break;
    case P_TSEMI: case P_OS1: case P_OS2: sprintf(o, "%+.3g semitones", v); break; case P_TSIZE: say_time(o, pg_seconds(v)); break; case P_TDENS: { float n = pg_overlap(v); sprintf(o, n < 9.95f ? "%.1f at once" : "%.0f at once", n); break; } case P_TFADE: if (v <= 0) strcpy(o, "none"); else if (v >= 1) strcpy(o, "the whole grain"); else say_time(o, .5f * pg_fade(v) * pg_seconds(g(P_TSIZE))); break;
    case P_TOCT: if (v < 1) strcpy(o, "no"); else sprintf(o, "%d up and down", (int)v); break; case P_TSCAT: { float c = 1200 * v * v; sprintf(o, c < 99.5f ? "%.0f cents" : "%.1f semitones", c < 99.5f ? c : c / 100); break; } case P_YOCT: sprintf(o, "%+d", (int)v); break; case P_YVOICES: sprintf(o, "%d", (int)v); break; case P_RSPEED: sprintf(o, "x %.1f", v); break;
    case P_CC1: case P_CC2: case P_CC3: case P_CC4: case P_CC5: case P_CC6: case P_CC7: if (v < 0) strcpy(o, "off"); else sprintf(o, "CC %d", (int)v); break; case P_MODEL: strcpy(o, pw_name(v)); break; case P_KIND: strcpy(o, kinds[(int)v]); break; case P_DRONE: if ((int)g(P_MODE) == M_FX && v < 1) v = 13; if (v < 1) strcpy(o, "follows you"); else nname(440 * powf(2, (v + 23 - 69) / 12), o), *strchr(o, ' ') = 0; break; case P_MPE: strcpy(o, v < 1 ? is_dm(atomic_load(&from_dev)) ? "DM48X: a channel a note" : "when it says so" : v < 2 ? "yes" : v < 3 ? "no" : "a channel a note"); break; case P_OUT: strcpy(o, v < 1 ? "no" : v < 2 ? "as MPE" : v < 3 || (int)g(P_MODE) == M_HORN ? "on one channel" : "chords, one channel"); break; case P_PORT: snprintf(o, 40, "%.39s", to_name[0] ? to_name : "all but the player"); break; case P_HTAIL: if (px_tail(v) < .9995f) sprintf(o, "%.0f ms", px_tail(v) * 1000); else sprintf(o, "%.1f s", px_tail(v)); break;
    case P_KFUP: case P_KFDOWN: case P_KATT: case P_KDEC: case P_KREL: case P_EATT: case P_FUP: case P_FDECAY: case P_EREL: case P_FDOWN: { float t = i == P_EATT || i == P_FUP || i == P_KATT || i == P_KFUP ? py_rise(v) : i == P_FDOWN || i == P_KFDOWN ? fx_slow(v) : py_fall(v); if (t <= 0) strcpy(o, "at once"); else if (t < .9995f) sprintf(o, "%.0f ms", t * 1000); else sprintf(o, "%.1f s", t); break; }
    case P_YGLIDE: case P_HGLIDE: case P_OGLIDE: if (v <= 0) strcpy(o, "off"); else if (py_slide(v) < .9995f) sprintf(o, "%.0f ms", py_slide(v) * 1000); else sprintf(o, "%.1f s", py_slide(v)); break; case P_BSCALE: strcpy(o, v > .5f ? "learns yours" : "fixed"); break; case P_ONLYSLUR: case P_HONLY: strcpy(o, v > .5f ? "slurred notes only" : "all notes"); break; case P_PLAYER: strcpy(o, player[(int)v].name); break; case P_PHRASE: strcpy(o, v > .5f ? "partials, for any speed" : "the sound, for all engines"); break;
    case P_ULEN: case P_GLEN: case P_MLEN: case P_UBLOOM: case P_NCATCH: case P_NFADE: { float t = i == P_ULEN ? u_time(v) : i == P_GLEN ? g_long(v) : i == P_MLEN ? m_long(v) : i == P_UBLOOM ? u_bloom(v) : i == P_NCATCH ? n_catch(v) : n_fade(v); if (t < .9995f) sprintf(o, "%.0f ms", t * 1000); else sprintf(o, t < 9.95f ? "%.1f s" : "%.0f s", t); break; }
    case P_ZTIME: if (fabsf(v) < .004f) strcpy(o, "stands still"); else sprintf(o, v < 0 ? "x %.2f back- wards" : "x %.2f", fabsf(v)); break; case P_ZPITCH: case P_ZFORM: sprintf(o, fabsf(v - rintf(v)) < .01f ? "%+.0f st" : "%+.1f st", v); break; case P_ZBEATS: if (v < 1) strcpy(o, "as it is"); else sprintf(o, "%d", (int)v); break; case P_ZKIND: strcpy(o, v > .5f ? "grainy" : "detailed"); break;
    case P_MSLOW: sprintf(o, "%.0f times", m_slow(v)); break; case P_CSTEP: strcpy(o, l_name[(int)v]); break; case P_GLOW: sprintf(o, "C%d", (int)v); break; case P_GTUNE: { static const char *const t[WT_KINDS] = {"the key", "all twelve", "root and fifth", "notes heard"}; strcpy(o, t[(int)v]); break; }
    case P_UOCT: case P_NOCT: if (fabsf(v) < .004f) strcpy(o, "none"); else sprintf(o, "%.0f%% %s", fabsf(v) * 100, v > 0 ? "over" : "under"); break;
    case P_SAVED: if (v < 1 || v > nphr) sprintf(o, nphr ? "none (%d there)" : "none there yet", nphr); else snprintf(o, 36, "%.*s", (int)strlen(phr[(int)v - 1]) - 4, phr[(int)v - 1]); break;
    case P_KEEPS: case P_LEGATO: case P_SLUR: case P_CHORDS: case P_KEEP: case P_STEPS: case P_FEEDS: strcpy(o, v > .5f ? "yes" : "no"); break; case P_KEY: strcpy(o, keys[(int)v]); break; case P_NOTES: strcpy(o, ps_name(v)); break; case P_TUNE: snprintf(o, 40, "%s", pt_name(v)); break; case P_BEND: sprintf(o, "%d semitones", (int)v); break; default: sprintf(o, par[i].lo < 0 ? "%+d%%" : "%d%%", (int)lrintf(v * 100)); }
}
static int lev(int layer) { return runs(layer) && (g(layer) > 0 || (area() == M_HORN && layer == P_SYNTH)); }
static int in_use(int k)
{
    int fx_ = (int)g(P_MODE) == M_FX;
    if (k == P_PORT || k == P_STEPS || k == P_CC7 || (k >= P_CC1 && k <= P_CC6)) return g(P_OUT) > .5f;
    if (k >= P_H1 && k <= P_HRUB) return 1; if (k == P_LEVEL || k == P_LEVEL2) return inst_at(k == P_LEVEL2) >= 0; if (k >= P_BRIGHT && k <= P_SPACE) { int any = 0; for (int i = 0; i < 2; i++) { int x = inst_at(i); any |= x >= 0 && (x < PW_SYNTH || (k != P_AIRN && k != P_GROWL)); } return any; } if (k == P_HGLIDE) return g(P_SLUR) > .5f; if (k == P_HONLY) return g(P_SLUR) > .5f && g(P_HGLIDE) > 0; if (!fx_ && (k <= P_FEEDS || k == P_MODEL2 || area() == M_MIC)) return 1; if (!fx_ && k == P_KEEP) return 0;
    if (k == P_RESYN || k == P_VOC || k == P_SYNTH || k == P_TEX) return runs(k);
    if (k == P_CHORDS && mono() && !lev(P_RESYN) && !lev(P_VOC)) return 0; if (k == P_YVOICES && mono()) return 0;
    if (k == P_ONLYSLUR) return g(P_YGLIDE) > 0; if (k == P_LEGATO) return lev(P_SYNTH) || lev(P_VOC); if (k == P_YGLIDE) return lev(P_SYNTH) || lev(P_VOC) || lev(P_RESYN); if (k == P_PLAYER) return g(P_FROM) < 1; if (k == P_PHRASE) return lev(P_RESYN); if (k == P_DRONE) return (int)g(P_FROM) == FX_DRONE; if (k == P_CHORDS) return g(P_FROM) < 1 && !player[(int)g(P_PLAYER)].one; if (k == P_MPE || k == P_BEND) return (int)g(P_FROM) == FX_PLAYED;
    if (k == P_BSCALE) return 1; if (k == P_SSYN) return g(P_SREADY) > 0 && (lev(P_SYNTH) || inst_at(0) >= 0 || inst_at(1) >= 0); if (k == P_SREADY || k == P_SSOFT) return k == P_SREADY || g(P_SREADY) > 0; if (k == P_SVOC) return g(P_SREADY) > 0 && (lev(P_VOC) || (routed() >= FR_A_VOC_B && routed() <= FR_YOU_VOC));
    if (k >= P_ZTIME) return 1; if (k >= P_WSUS && k <= P_WCUT) return runs(k); if (k >= P_ULEN) { static const int from[WA_KINDS + 1] = {P_ULEN, P_GLEN, P_MSLOW, P_NCATCH, P_CSTEP, P_ZTIME}; int w = 0; while (k >= from[w + 1]) w++; if (!runs(P_WSUS + w)) return 0; return k != P_GLOW || (int)g(P_GTUNE) != WT_HEARD; }
    if (k >= P_FILT) return runs(P_FILT) && (k < P_VKIND || g(P_KDRIVE) > 0 || atomic_load(&mv_by[P_KDRIVE])) && (k != P_KSHAPE || (int)g(P_KMODEL) != PL_DIODE) && ((k != P_KFUP && k != P_KFDOWN) || g(P_KFOL) != 0 || atomic_load(&mv_by[P_KFOL])) && (k < P_KATT || k > P_KREL || g(P_KENV) != 0 || atomic_load(&mv_by[P_KENV])); if (k == P_TSYNC) return lev(P_TEX); if (k >= P_LFO) { int y = g(P_LSYNC) > 0; return k == P_LSPEED ? !y : k == P_TEMPO ? y || g(P_ZBEATS) > 0 || (g(P_TSYNC) > 0 && lev(P_TEX)) || lev(P_WCUT) : 1; } if (k >= P_OCT) return runs(P_OCT) && (k < P_OS1 || k == P_OL1 || k == P_OL2 || k == P_OGLIDE || g(k + 1) > 0); if (k >= P_CAL) return (k != P_LOW && k != P_HIGH) || g(P_FROM) < 1; if (k >= P_ROUTE) { if (k == P_ROUTE && (place_at(0) == FL_FILT || place_at(1) == FL_FILT)) return 0; if (k == P_BALANCE) return place_at(0) && place_at(1) && place_at(0) != place_at(1) && (routed() == FR_MIX || g(P_XPLAIN) > 0 || (g(P_XDEPTH) < 1 && (routed() == FR_RING || (routed() >= FR_A_VOC_B && routed() <= FR_YOU_VOC)))); int a = place_at(0), b = place_at(1), q = g(P_ROUTE), z = routed(); return k == P_ROUTE ? z == q && a && b && a != b : k == P_XPLAIN ? z != FR_MIX : z != FR_MIX && z < (k == P_XTONE ? FR_A_VOC_B : FR_A_IN_B); }
    if (k == P_RSPEED) return lev(P_RESYN) && atomic_load(&phrase_is) == PR_PHRASE; if (k == P_RFORM) return lev(P_RESYN) || lev(P_VOC);
    if ((k >= P_RPITCH && k <= P_RPULL) || k == P_KEY || k == P_NOTES || k == P_TUNE) return lev(P_RESYN) || g(P_HARMONY) > 0 || (k != P_TUNE && runs(P_WSTR) && (int)g(P_GTUNE) != WT_HEARD); if (k == P_ORDER) return g(P_ARP) > 0; if (k == P_YCUT || k == P_YLOUD || k == P_YBRIGHT) return (int)g(P_YFILT) != PF_MOUTH && (lev(P_SYNTH)); if (k >= P_MORPH && k <= P_FEEDBACK) return ((int)g(P_YWAVE) == PY_WEST || ((int)g(P_YWAVE2) == PY_WEST && g(P_YMIX2) > 0)) && (lev(P_SYNTH) || lev(P_VOC)); if (k == P_FENV || k == P_FOPEN) return lev(P_SYNTH) && (int)g(P_YFILT) != PF_MOUTH; if (k == P_FDECAY || (k >= P_EATT && k <= P_EREL)) return lev(P_SYNTH) && (int)g(P_YFILT) != PF_MOUTH && (g(P_FENV) != 0 || atomic_load(&mv_by[P_FENV])); if (k >= P_FOLD && k <= P_GATED) return lev(P_SYNTH); if (k == P_YSHAPE && (int)g(P_YWAVE) == PY_WEST && g(P_YMIX2) <= 0) return 0; if (k == P_YWAVE2 || k == P_YSTEP2 || k == P_YMIX2 || k == P_KEEP) return lev(P_SYNTH) || lev(P_VOC); if (k == P_YFILT || k == P_YDIRT || k == P_YDRIVE) return lev(P_SYNTH); if (k >= P_YWAVE && k <= P_YVOICES) return lev(P_SYNTH) || lev(P_VOC); if ((k >= P_TSIZE && k <= P_TPITCH) || (k >= P_TDENS && k <= P_TSUB3)) return lev(P_TEX); if (k == P_RSUB2 || k == P_RSUB3) return lev(P_RESYN);
    return 1;
}
/* a closer look at one setting: finer steps, what it does, and what moves it */
static int pop, pop_at;       /* open; its line: the value, moved by, how far */
/* what a setting is called: the electronic instruments have names of their own for two */
static const char *const e_groups[] = {"your own sound", "a wash", "a synth", "acoustic", ""}; static int e_at(int k, int16_t *to, int8_t *group, int *n);
static const char *title(int k)
{
    int m = own_of; const char *n = par[k].name; if (m >= 0 && k >= P_H1 && k <= P_H4) return px_kind[m].set[k - P_H1].name;
    if (k == P_GROWL && (own_at(0) >= 0 || own_at(1) >= 0)) return "Dirt"; if (k == P_ENGINE || k == P_MODEL || k == P_ENGINE2 || k == P_MODEL2) { static char t[2][40]; const int b = k == P_ENGINE2 || k == P_MODEL2; int16_t to[48]; int8_t gr[48]; int c, i = e_at(k, to, gr, &c); snprintf(t[b], sizeof *t, gr[i] == 4 ? "Engine %c" : "Engine %c: %s", b ? 'B' : 'A', e_groups[gr[i]]); return t[b]; } if (k == P_LEVEL) return area() == M_HORN ? "Level of A" : "Instrument A"; if (k == P_LEVEL2) return area() == M_HORN ? "Level of B" : "Instrument B"; if (k == P_TEX && area() == M_HORN) return "Level of the grains"; return strncmp(n, "Mic: ", 5) ? n : n + 5;
}
static const char *about(int k)
{
    static const char *const kind[PW_MODELS] = {"Reed and cylinder.", "Reed and cone.", "A jet of air.", "A free reed, as in a harmonica."}; int hx = own_of;
    if ((k == P_ENGINE || k == P_ENGINE2 || k == P_MODEL2) && is_wash(place_at(k != P_ENGINE))) return about(P_WSUS + place_at(k != P_ENGINE) - FL_WASH);
    if (k == P_MODEL || k == P_MODEL2 || k == P_ENGINE || k == P_ENGINE2) { int m = inst_at(k == P_MODEL2 || k == P_ENGINE2); if (m >= PW_SYNTH) return "Plain waveforms to west coast: OSC, FILTER and ENV are its pages."; if (m >= 0) return m < PW_MODELS ? kind[m] : px_kind[m - PW_MODELS].what; if (k == P_MODEL2) return "One more, played by the same notes. ROUTING says how they meet."; } if (hx >= 0 && k >= P_H1 && k <= P_H4) return px_kind[hx].set[k - P_H1].what;
    if (k == P_HTAIL) return "How long a note rings on: 20 ms to 8 s."; if (k == P_HRUB) return "A warm growl between notes blown together. One alone never changes.";
    switch (k) {
    case P_OWN: return "Your sound as it comes in, not delayed. 0 if you blend it in the mixer."; case P_RESYN: return "Your sound built again from its partials and breath."; case P_SYNTH: return "Oscillators and a filter, played by your notes and loudness."; case P_VOC: return "Your spectrum on the synth's oscillators."; case P_TEX: return "A cloud made of what you have just played.";
    case P_FROM: return "Who plays the resynthesis, synth and vocoder. Your sound shapes them."; case P_CHORDS: return "Up to four notes at once. Off: one, whatever sounds."; case P_DRONE: return "The note it stays on, for sounds with no pitch of their own.";
    case P_RPITCH: return "Moves the notes. The formants stay where they are."; case P_RFORM: return "Moves the formants, and the vocoder's: a larger or smaller body."; case P_RHARM: return "New harmonics over each note, up to the 16th."; case P_RSUB: return "An octave under all of it, made of your sound. Mix the three."; case P_RSUB2: return "Two octaves under."; case P_RSUB3: return "Three octaves under. For high sounds."; case P_RSPREAD: return "Partials further apart, or closer: bells, metal, glass."; case P_RBLUR: return "Each partial takes its time: from a smear to a held cloud.";
    case P_RDETAIL: return "How many partials: 3 at 0, 48 at 100%. Fewer is lighter work."; case P_RBREATH: return "The noise between the partials. 50% is as played."; case P_RPULL: return "Every partial goes to the nearest note of Key and Notes in the key."; case P_RSPEED: return "For a phrase (F1): 0 stands still, below 0 is backwards.";
    case P_YWAVE: return "\"The sound itself\" goes straight into the filter: the quickest of all."; case P_YSHAPE: return "Folding, detune, pulse width or FM depth, as the waveform has it."; case P_YCUT: return "Where the filter starts. It follows the notes by half."; case P_YRES: return "How much the filter sings."; case P_YLOUD: return "Play harder and the filter opens."; case P_YBRIGHT: return "A brighter sound opens the filter.";
    case P_YATT: return "3 ms to 1 s."; case P_YREL: return "How long a note rings on: 10 ms to 5 s."; case P_YGLIDE: return "How long the pitch takes to the next note. It smooths small steps too."; case P_YVOICES: return "How many can ring at once. Fewer is lighter work."; case P_TSIZE: return "4 ms, a buzz, to 4 s, a wash. Your sound takes that long to swell."; case P_TDENS: return "Under 1 there are gaps between grains. 32 is a solid wash.";
    case P_ROUTE: return "How A and B meet. Into: one goes through the other, not beside it."; case P_CAL: return "A: follow three steps, and level, gate and range are set."; case P_TRIM: return "Louder or softer from the start, your original sound too."; case P_LOW: return "Nothing lower is heard as a note. 0: as You play has it."; case P_HIGH: return "Nothing higher is heard as a note."; case P_STEADY: return "If notes jump: up. Each step waits longer for a new one: 11 ms or so."; case P_SENSE: return "Higher for a faint, breathy or rough sound; lower if noise has notes."; case P_MARKS: return "The red lines, and what they move: higher follows, lower is calmer.";
    case P_TSYNC: return "Grains start on the beat, of a MIDI clock or of Tempo (LFOS). Denser: more together."; case P_LTO: return "One setting of the engines there now. For more: Moved by, in the details of a setting."; case P_LAMT: return "How far it swings; below 0 the other way up."; case P_LSPEED: return "From 50 seconds long to 20 a second."; case P_LSYNC: return "In time with a MIDI clock; with none, with the tempo set here."; case P_LPHASE: return "Where in its wave it starts: two LFOs apart, or together."; case P_TEMPO: return "For the synced ones, while no MIDI clock comes in.";
    case P_FILT: return "How loud it comes out of the filter."; case P_KMODEL: { static const char *const t[PL_N] = {"After the CEM3372: the lows stay, up to seven shapes.", "Four poles in a ladder: the lows give way to the resonance.", "Two poles, after the SEM: open and gentle. Never sings by itself.", "Two poles that ring for long, louder and softer all by themselves.", "The Serge, down to 4 Hz: slower than a note. Notes make it ring.", "Two poles and diodes: rude, louder with resonance, sings.", "Two poles that clip as they come back: screams.", "Four poles leaning on one another, as in a 303: round, then squelch.", "Two poles, after Ray Wilson's: clean, and sings at the top."}; return t[(int)g(P_KMODEL)]; } case P_KSHAPE: return "What it lets through. 24 and 12: how steep, dB an octave."; case P_KCUT: return "Where the filter stands, for an A under middle C."; case P_KRES: return "How much it sings at the cutoff. Each model has its own way."; case P_KDRIVE: return "0: none. Warm, then rough. More about it on the DRIVE page."; case P_VKIND: return "Soft: rounded. Preamp: two transistors, as in a guitar pedal."; case P_VAFTER: return "Before: the filter tames it. After: the resonance is driven too."; case P_VTONE: return "Down: takes the edge off the drive."; case P_VLEVEL: return "How loud the drive comes out. Before a filter it pushes that too."; case P_KTRACK: return "Higher notes open it: at 100% as far as they are higher."; case P_KFOL: return "Sing or play louder and it opens. Below 0: it closes."; case P_KFUP: return "How long the follower takes to open: at once, to 2 s."; case P_KFDOWN: return "How long the follower takes to fall back: at once, to 5 s."; case P_KENV: return "Each note moves it up and back. Below 0: down and back."; case P_KATT: return "How long it takes to open: at once, to 2 s."; case P_KDEC: return "How long it takes to fall to the sustain: 10 ms to 3 s."; case P_KSUS: return "Where it stays while the note lasts."; case P_KREL: return "How long it takes to close after the note: 10 ms to 3 s.";
    case P_O1: case P_O2: case P_O3: return "All you play, chords too. No notes to find, so it is quick."; case P_OTONE: return "Lower: a rounder, darker bass."; case P_OS1: case P_OS2: return "Everything moved by this, up or down. With R2 held, an octave a step."; case P_OGLIDE: return "How long a shift takes to its new place, as you or a slow wave move it.";
    case P_BALANCE: return "Left is more of A, right more of B. For the mix, and for what is plain."; case P_XDEPTH: return "How far one moves the other."; case P_XTONE: return "Lower: a rounder modulator, and a clearer result."; case P_XPLAIN: return "The two engines as they are, under what they make of each other.";
    case P_TFADE: return "Each grain's fade in and out. None: hard edges, which click."; case P_TWIDE: return "0 all in the middle, 100% from one side to the other."; case P_TSEMI: return "Three octaves down to three up. With R2 held, an octave a step."; case P_TOCT: return "Each grain jumps to an octave of its own, up to this far away.";
    case P_TSCAT: return "Each grain is a little off: a chorus, then a cluster."; case P_TSUB1: return "Under each grain, a second one an octave lower. Mix the three freely."; case P_TSUB2: return "Two octaves lower."; case P_TSUB3: return "Three octaves lower."; case P_TREACH: return "How far back the grains are taken from: now, to 5 seconds ago."; case P_GATE: return "Quieter than this is taken as silence.";
    case P_ENGINE: return "What is made of your sound. Its level is on this page too."; case P_ENGINE2: return "One more, with its own pages. ROUTING says how the two meet."; case P_SOUND: return "A starting point. It sets the layers, the synth and what it needs."; case P_MORPH: return "West coast: sine, triangle, square, saw, and your sound's own wave."; case P_FM: return "West coast: a sine bends the waveform. Softly at first."; case P_RATIO: return "The bending sine's pitch to the note's. Whole numbers ring true."; case P_FEEDBACK: return "The bending sine bends itself too: brighter, then rough.";
    case P_FOLD: return "Folds any waveform over on itself, up to two times and more."; case P_SYM: return "Folds one side sooner: even harmonics."; case P_GATED: return "A quieter note is a duller one too, as through a vactrol."; case P_FENV: return "Each note moves the filter up and back. Below 0: down and back."; case P_EATT: return "How long it takes to open: at once, to 2 s."; case P_FDECAY: return "How long it takes to fall to the sustain: 10 ms to 3 s."; case P_ESUS: return "Where it stays while the note lasts."; case P_EREL: return "How long it takes to close after the note: 10 ms to 3 s."; case P_LEGATO: return "Yes: a slurred note only changes the pitch. Tongue it to start afresh."; case P_ONLYSLUR: case P_HONLY: return "Slurred: a tongued note starts on its own pitch, at once.";
    case P_PLAYER: return "It listens only for notes this can play. For a harmonica also octaves."; case P_KEEPS: return "F1 keeps the sound and the settings in the app's phrases folder."; case P_SAVED: return "It goes round in place of the mic. A here: play it, and back to live."; case P_PHRASE: return "Partials: only resynthesis, but Phrase speed can slow or reverse it."; case P_HGLIDE: return "How long the pitch takes from one note to the next, for one note, slurred.";
    case P_FOPEN: return "Your loudness, at the speed of its slews, opens the filter, or closes it."; case P_FSENS: return "Higher for a quiet sound. The bar at the top right should move freely."; case P_FUP: return "The longest it takes to rise: at once, to 2 s."; case P_FDOWN: return "The longest it takes to fall: at once, to 5 s.";
    case P_YWAVE2: return "A second oscillator beside the first."; case P_YSTEP2: return "How far from the first: 7 is a fifth, 12 an octave, .1 a slow beat."; case P_YMIX2: return "0 only the first, 50% both, 100% only the second."; case P_YFILT: return "\"Your mouth\": your two formants shape it, as if it were sung.";
    case P_YDIRT: return "Warm rounds off, fold adds harmonics, crush makes it coarse."; case P_YDRIVE: return "Before the filter, for each voice alone: chords stay clear."; case P_KEEP: return "Yes: the waveform made from the sound stays as it is now. Play on with it.";
    case P_HARMONY: return "Notes added in the key, for the synth and vocoder."; case P_ARP: return "The notes of a chord or harmony in turn. 0: together."; case P_ORDER: return "The order they come in."; case P_WAVE: return "The speed of \"a slow wave\", which can move other settings.";
    case P_WSUS: return "Each note goes on by itself and dies away. New ones lie over it."; case P_WSTR: return "Strings beside you: each rings when you play near its note."; case P_WSME: return "What you play, many times slower: a breath becomes a wash."; case P_WDRO: return "The last note you held goes on, until you hold another."; case P_WCUT: return "Your sound cut up on the beat, of a MIDI clock or of Tempo.";
    case P_ULEN: return "How long a note takes to die: half a second to a minute."; case P_UBLOOM: return "How slowly it opens after you start the note: 10 ms to 3 s."; case P_UDARK: return "How much of its top it loses on the way."; case P_UOCT: case P_NOCT: return "The same an octave under (below 0) or over it, mixed in."; case P_GLEN: return "How long they ring: 0.3 to 30 s. High ones less, as strings do."; case P_GDARK: return "Steel at 0, gut at 100%."; case P_GTUNE: return "Which notes have a string. The key: Key and Scale, here."; case P_GLOW: return "The lowest string. There are 24."; case P_GBUZZ: return "As a sitar's bridge: more, the harder a string rings.";
    case P_MSLOW: return "Time goes this many times slower: 2 to 64."; case P_MBLUR: return "From pieces you can tell apart to a cloud."; case P_MLEN: return "How long a wash takes to die: half a second to 30 s."; case P_MDARK: case P_NDARK: return "Less of the top."; case P_NCATCH: return "How long a note has to be held to become the drone."; case P_NFADE: return "How long from one drone to the next: 50 ms to 10 s."; case P_NSWAY: return "It moves a little by itself: darker, lighter, side to side.";
    case P_ZTIME: return "How fast the phrase (F1) goes by. 0 stands still, below is backwards."; case P_ZPITCH: return "The phrase higher or lower, as fast as before. L2: cents."; case P_ZFORM: return "Its character smaller or larger; the notes stay."; case P_ZBEATS: return "So many beats long, of a MIDI clock or of Tempo. Time goes on top."; case P_ZKIND: return "Detailed: true to the sound. Grainy: six bands, hard joins.";
    case P_CSTEP: return "A step's length, in a MIDI clock's beat, or in Tempo's."; case P_CMUCH: return "How many of the steps are cut. The others are as you play."; case P_CBACK: return "How often a step is heard backwards."; case P_CAGAIN: return "How often a step is a small piece, two to eight times."; case P_CJUMP: return "How often a step is an octave up or down."; case P_CGATE: return "How much of each step is heard before a gap.";
    case P_SSYN: return "An s, a breath or a click goes with the synth's notes, at once. 0: silence there."; case P_BSCALE: return "Fixed: the same sound always reads the same. Or against your own usual."; case P_SREADY: return "Higher: more counts as an s, a sh, a z. 0: it doesn't listen for them."; case P_SSOFT: return "How much softer an s goes to the engines. Your own sound keeps it."; case P_SVOC: return "Noise for each s, so that words come through the vocoder."; case P_CC7: return "How much of the sound is an s: 0 to 127.";
    case P_BEND: return "Semitones for a full bend, for a controller that doesn't say."; case P_SLUR: return "For a wind controller on one channel. Off: chords."; default: return k >= P_CC1 && k <= P_CC6 ? "The controller number it is sent as. Below 0: off." : ""; }
}
static int moves(int k) { return movable(k) && (area() == M_FX || (area() == M_HORN && k >= P_YWAVE)); }        /* can something move it? */
static float fine(int k) { return par[k].step < 1 ? par[k].hi - par[k].lo > 2.5f ? .01f : .002f : k == P_RPITCH || k == P_ZPITCH || k == P_RFORM || k == P_YSTEP2 || k == P_TSEMI || k == P_OS1 || k == P_OS2 ? .05f : par[k].step; }
/* a wave, drawn in w by h; random ones: what is coming this time and the next three */
static void draw_wave(int x, int y, int w, int h, int kind, float amount, unsigned turn, uint32_t c)
{
    const int many = kind >= LW_STEPS ? 4 : 1; int last = 0; for (int i = 0; i < w; i++) { float p = (float)i * many / w; int q = (int)p; int v = (int)(.5f * h - .48f * h * amount * l_wave(kind, p - q, turn + q)); if (!i) last = v; gfx_fill(x + i, y + (v < last ? v : last), 2, abs(v - last) + 2, c); last = v; }
}
/* a slider has room for nine letters: what its setting is called there, and what it says. The foot of the page has all of it */
static const char *brief(int k)
{
    switch (k) { case P_ENGINE: case P_MODEL: return "Engine A"; case P_ENGINE2: case P_MODEL2: return "Engine B"; case P_TEX: return area() == M_HORN ? "Grains" : NULL; case P_BALANCE: return "A to B mix"; case P_XDEPTH: return "Depth"; case P_XTONE: return "Mod. tone"; case P_XPLAIN: return "Plain A and B"; case P_SLUR: return "One note"; case P_HONLY: case P_ONLYSLUR: return "Glide when"; case P_HGLIDE: return "Portamento"; case P_FEEDBACK: return "FM feed- back"; case P_KEEP: return "Keep its wave"; case P_YWAVE2: return "Second wave"; case P_YSTEP2: return "Second, tuned"; case P_YMIX2: return "Second, level";
    case P_YLOUD: return "Loudness opens"; case P_YBRIGHT: return "Bright opens"; case P_FENV: return "Envelope amount"; case P_FOPEN: return "Follower amount"; case P_FSENS: return "Follower input"; case P_FUP: return "Follower up"; case P_FDOWN: return "Follower down"; case P_TOCT: return "Octave spread"; case P_TSUB1: case P_RSUB: return "1 octave under"; case P_TSUB2: case P_RSUB2: return "2 octaves under"; case P_TSUB3: case P_RSUB3: return "3 octaves under"; case P_NOTES: return "Scale"; case P_MPE: return "MPE in"; case P_STEPS: return "New note each step"; case P_SOURCE: return "Own to replaced";
    case P_ZTIME: return "Time"; case P_ZPITCH: return "Pitch"; case P_ZFORM: return "Formant"; case P_ZBEATS: return "Beats"; case P_ZKIND: return "Char- acter";
    case P_CC1: return "CC: loudness"; case P_CC2: return "CC: breath"; case P_CC3: return "CC: bright"; case P_CC5: return "CC: jaw"; case P_CC6: return "CC: tongue"; case P_CC4: return "CC: middle"; case P_CC7: return "CC: S sounds"; case P_SREADY: return "Hear S sounds"; case P_BSCALE: return "Brightness scale"; case P_SSYN: return "S in the synth"; case P_WSUS: return "Sustainer level"; case P_WSTR: return "Strings level"; case P_WSME: return "Smear level"; case P_WDRO: return "Drone level"; case P_WCUT: return "Shredder level"; case P_ULEN: case P_MLEN: return "Length"; case P_UDARK: case P_MDARK: return "Darkens"; case P_GDARK: case P_NDARK: return "Darker"; case P_UOCT: case P_NOCT: return "Octave beside"; case P_UWIDE: case P_GWIDE: case P_MWIDE: case P_NWIDE: case P_CWIDE: return "Width"; case P_GLEN: return "Ring"; case P_GTUNE: return "Tuned to"; case P_GLOW: return "Lowest"; case P_GBUZZ: return "Buzz"; case P_MSLOW: return "How slow"; case P_MBLUR: return "Blur"; case P_NCATCH: return "Held for"; case P_NFADE: return "Cross- fade"; case P_NSWAY: return "Sway"; case P_CSTEP: return "Step"; case P_CMUCH: return "How much"; case P_CBACK: return "Back- wards"; case P_CAGAIN: return "Repeats"; case P_CJUMP: return "Octaves"; case P_CGATE: return "Piece length"; case P_SSOFT: return "S softer"; case P_SVOC: return "S in the vocoder"; case P_KEEPS: return "Save phrases"; case P_FEEDS: return "Outputs 3 to 6"; case P_ARP: return "One by one"; case P_RPULL: return "To the key"; case P_HRUB: return "Notes rub"; case P_LTO: return "Goes to"; case P_MODE: return "What it does"; case P_FILT: return "Filter level"; case P_KMODEL: return "Model"; case P_KSHAPE: return "Shape"; case P_KCUT: return "Cutoff"; case P_KRES: return "Resonance"; case P_KDRIVE: return "Drive"; case P_VKIND: return "Kind"; case P_VAFTER: return "Goes"; case P_VTONE: return "Tone"; case P_VLEVEL: return "Level"; case P_KTRACK: return "Follows note"; case P_KFOL: return "Follower amount"; case P_KFUP: return "Follower up"; case P_KFDOWN: return "Follower down"; case P_KENV: return "Envelope amount"; case P_KATT: return "Attack"; case P_KDEC: return "Decay"; case P_KSUS: return "Sustain"; case P_KREL: return "Release"; } return NULL;
}
static int slides(int k) { return par[k].step < 1 || k == P_TSEMI || k == P_OS1 || k == P_OS2 || k == P_RPITCH || k == P_ZPITCH || k == P_RFORM || k == P_YSTEP2 || k == P_TRIM || k == P_TEMPO || k == P_VLEVEL; }
static void worth(int k, char *o)      /* a slider's value, in nine letters */
{
    float v = g(k); if (k == P_BALANCE) { if (fabsf(v) < .004f) strcpy(o, "even"); else sprintf(o, "%c +%.0f%%", v < 0 ? 'A' : 'B', fabsf(v) * 100); return; } if (k == P_TEMPO) { sprintf(o, "%.0f", atomic_load(&tempo_now) > 0 ? atomic_load(&tempo_now) : v); return; } shown(k, o);
    static const char *const cut[][2] = {{" semitones", " st"}, {" a second", " /s"}, {" s long", " s"}, {" at once", ""}, {"the whole grain", "whole"}}; for (int i = 0; i < 5; i++) { char *q = strstr(o, cut[i][0]); if (q && strcmp(o, "at once")) strcpy(q, cut[i][1]); }
}
/* in lines of nine letters, long words in two; how many lines */
static int lines_of(const char *s, char out[][10], int most)
{
    static const char *const two[][2] = {{"polyphonic", "poly-"}, {"resynthesis", "resyn-"}, {"brightness", "bright-"}, {"portamento", "porta-"}, {"modulation", "modu-"}, {"instrument", "instru-"}, {"sensitivity", "sensi-"}, {"steadiness", "steadi-"}, {"mixolydian", "mixo-"}, {"pentatonic", "penta-"}}; int n = 0; out[0][0] = 0; char w[64];
    while (*s && n < most) { int l = strcspn(s, " "); snprintf(w, sizeof w, "%.*s", l, s); s += l; while (*s == ' ') s++; char *q = w;
        while (*q && n < most) { int len = strlen(q), have = strlen(out[n]), room = have ? 8 - have : 9; if (len <= room) { if (have) strcat(out[n], " "); strcat(out[n], q); break; } if (have) { if (++n < most) out[n][0] = 0; continue; }
            int c = 9, dash = 0; for (int i = 0; i < 10; i++) if (!strncasecmp(q, two[i][0], strlen(two[i][0]))) c = strlen(two[i][1]) - 1, dash = 1; snprintf(out[n], 10, "%.*s%s", c, q, dash ? "-" : ""); q += c; if (++n < most) out[n][0] = 0; } }
    return n < most && out[n][0] ? n + 1 : n;
}
static void cell(int x, int y, int h, int k, int on, int used)
{
    char ls[6][10], t[64], a[64]; const uint32_t q = used ? ACC : 0x506065; const char *nm = brief(k); if (!nm) nm = title(k); snprintf(t, sizeof t, "%c%s", nm[0] >= 'a' && nm[0] <= 'z' ? nm[0] - 32 : nm[0], nm + 1); gfx_fill(x, y, 86, h, on ? 0x2c4047 : PAN); if (on) gfx_fill(x, y, 86, 4, ACC);
    int n = lines_of(t, ls, 2); for (int i = 0; i < n; i++) txt(x + 4, y + 6 + 16 * i, ls[i], used ? on ? INK : 0xb4c0c0 : 0x506065); if (atomic_load(&mv_by[k]) && moves(k)) gfx_disc(x + 78, y + h - 12, 4, HOT);
    if (k == P_LSHAPE) draw_wave(x + 5, y + 104, 76, 40, (int)g(k), 1, 3, q); if (!slides(k)) { shown(k, a); n = lines_of(a, ls, 5); for (int i = 0; i < n; i++) txt(x + 4, y + 58 + 17 * i, ls[i], q); return; }
    float lo = par[k].lo, hi = par[k].hi, u = (g(k) - lo) / (hi - lo); u = u < 0 ? 0 : u > 1 ? 1 : u; const int top = y + 48, len = h - 76, z = top + len - (int)(len * u), o = lo < 0 ? top + len - (int)(len * -lo / (hi - lo)) : top + len; gfx_fill(x + 40, top, 6, len, BG); gfx_fill(x + 40, z < o ? z : o, 6, abs(z - o) + 1, q); if (lo < 0) gfx_fill(x + 34, o, 18, 2, q);
    if (used && moves(k) && atomic_load(&mv_by[k])) { float e = u + atomic_load(&mv_far[k]); e = e < 0 ? 0 : e > 1 ? 1 : e; int b = top + len - (int)(len * e); gfx_fill(x + 49, z < b ? z : b, 3, abs(z - b) + 1, HOT); }       /* how far it is moved */
    gfx_fill(x + 27, z - 4, 32, 9, on ? INK : q); worth(k, a); a[9] = 0; txt(x + 4, y + h - 21, a, q);
}
static void draw_pop(int k, const char *nm)
{
    char a[40], t[96]; const int x = 28, y = 186, w = 584; gfx_fill(x - 3, y - 3, w + 6, 226, ACC); gfx_fill(x, y, w, 220, BG); gfx_text(x + 16, y + 10, nm, ACC, FONT_LARGE);
    float v = g(k); shown(k, a); if (par[k].step < 1 && k != P_ZTIME && k != P_ZFORM && k != P_RSPEED && k != P_ARP && k != P_WAVE) sprintf(a, "%.1f%%", v * 100); if (k == P_RPITCH || k == P_RFORM || k == P_YSTEP2) sprintf(a, "%+.2f semitones", v); if (k == P_RSPEED) sprintf(a, "x %.2f", v);
    int by = atomic_load(&mv_by[k]), n = moves(k) ? 3 : 1; float far_ = atomic_load(&mv_far[k]); const char *const names[3] = {"Value", "Moved by", "How far"};
    for (int i = 0; i < n; i++) { int q = y + 48 + 32 * i; gfx_fill(x + 8, q, w - 88, 28, i == pop_at ? 0x2c4047 : PAN); if (i == pop_at) gfx_fill(x + 8, q, 4, 28, ACC); txt(x + 22, q + 5, names[i], i == 2 && !by ? 0x506065 : INK); if (i == 2) sprintf(t, "%+d%%", (int)lrintf(far_ * 100)); txt(x + 130, q + 5, i == 0 ? a : i == 1 ? movers[by] : t, i == 2 && !by ? 0x506065 : ACC); }
    float lo = par[k].lo, span = par[k].hi - lo, u = (v - lo) / span; const int bx = x + w - 44, top = y + 18, len = 122, z = top + len - (int)(len * u); gfx_fill(bx, top, 8, len, PAN); gfx_fill(bx, z, 8, top + len - z, ACC); gfx_fill(bx - 14, z - 4, 36, 9, INK);
    if (n > 1 && by) { float e = u + far_; e = e < 0 ? 0 : e > 1 ? 1 : e; int b = top + len - (int)(len * e); gfx_fill(bx + 11, z < b ? z : b, 4, abs(z - b) + 1, HOT); }       /* where it can be moved to */
    { const char *w = about(k); int l = strlen(w), at = l; if (l > 60) { at = 60; while (at > 20 && w[at] != ' ') at--; } snprintf(t, sizeof t, "%.*s", at, w); txt(x + 16, y + 148, t, INK); if (at < l) txt(x + 16, y + 166, w + at + 1, INK); } txt(x + 16, y + 194, "X up  B down  L2 fine  L2+Y usual  SELECT back", DIM);
}
/* the top moves with the sound: drawn 25 times a second. The pages: only when something on them has changed */
static void top_bar(int x, float v, uint32_t c) { float d = v > 0 ? (20 * log10f(v) + 60) / 60 : 0; d = d < 0 ? 0 : d > 1 ? 1 : d; gfx_fill(x, 38, 294, 4, PAN); gfx_fill(x, 38, (int)(294 * d), 4, v > .97f ? HOT : c); }
static void draw_top(int mode, int y0)
{
    const int thin = y0 == PAGE_Y; gfx_fill(0, 0, W, y0, BG); char t[96], a[40]; int heard = 0; if (thin && mode) { t[0] = 0; for (int i = 0; i < PN_VOICES; i++) { float hz = atomic_load(&h_hz[i]); if (hz > 0) { nname(hz, a); if (heard++) { char *q = strchr(t, ' '); if (heard == 2 && q) *q = 0; *strchr(a, ' ') = 0; strcat(t, " "); } strcat(t, a); } } if (heard) gfx_text(16, heard > 1 ? 14 : 8, t, INK, heard > 1 ? FONT_SMALL : FONT_LARGE); }       /* on a page: the notes, where the name was */
    if (!heard) gfx_text(16, 8, "PNEUMA", ACC, FONT_LARGE);
    static const char *const areas[] = {"MPE / WIND", "MIC"}; for (int i = 0; i < 2; i++) { int x = i ? 368 : 190, on = (mode > 0) == i; txt(x, 14, areas[i], on ? INK : 0x506065); if (!on) txt(x + (i ? 36 : 99), 14, "R1", DIM); if (on) gfx_fill(x, 33, i ? 28 : 90, 3, ACC); }
    int ph = atomic_load(&phrase_is), tp = atomic_load(&tape.state); if (!ph && tp && mode) { snprintf(t, sizeof t, tp == TP_RECORD ? "RECORDING %.1f s" : "PHRASE %.1f s", atomic_load(&tape.len) / 48000.f); txt(440, 14, t, tp == TP_RECORD ? HOT : ACC); } else if (atomic_load(&frozen)) txt(440, 14, "FROZEN", HOT); else if (mode == M_FX && ph) { snprintf(t, sizeof t, ph == PR_RECORD ? "RECORDING %.1f s" : "PHRASE %.1f s", atomic_load(&phrase_s)); txt(440, 14, t, ph == PR_RECORD ? HOT : ACC); }
    if (thin) { if (usb_gone) { gfx_fill(0, 0, W, 34, HOT); snprintf(t, sizeof t, "%.28s has left USB. Check its cable and its power.", usb_name); txt(20, 9, t, BG); } top_bar(16, atomic_load(&m_in), ACC); if (!strcmp(here()->name, "ENV")) gfx_fill(330, 38, 294, 4, PAN), gfx_fill(330, 38, (int)(294 * atomic_load(&fx.follow)), 4, HOT); else top_bar(330, atomic_load(&m_out), ACC); float x = atomic_load(&m_load); snprintf(t, sizeof t, "%d%%", (int)(x * 100)); if (!usb_gone) txt(596, 14, t, x > .7f ? HOT : 0x506065); return; }
    if (usb_gone) { gfx_fill(12, 40, W - 24, 24, HOT); snprintf(t, sizeof t, "%.28s has left USB. Check its cable and its power.", usb_name); txt(20, 43, t, BG); } else {
    meter(16, 44, "In", atomic_load(&m_in), ACC); if (mode == M_FX && !strcmp(here()->name, "ENV")) txt(330, 44, "Follower", DIM), gfx_fill(414, 47, 186, 12, PAN), gfx_fill(414, 47, (int)(186 * atomic_load(&fx.follow)), 12, HOT); else meter(330, 44, "Out", atomic_load(&m_out), ACC); }
    { float x = atomic_load(&m_load); snprintf(t, sizeof t, "%d%%", (int)(x * 100)); txt(596, 14, t, x > .7f ? HOT : 0x506065); }        /* how much of its time the sound takes, at worst lately */
    if (mode) { static const char *const vn[8] = {"loud", "breath", "bright", "middle", "jaw", "tongue", "S", "voiced"}; static float hiss; const int top = 68, h = 80;
        gfx_fill(16, top, 392, h, PAN); for (int i = 0; i < 64; i++) { int b = (int)(atomic_load(&h_band[i]) * (h - 18)); gfx_fill(20 + 6 * i, top + h - b, 5, b, 0x3d6d68); }
        for (int i = 0; i < 2; i++) { float x = log2f(atomic_load(&h_form[i]) / 80) / 6.6439f; if (x > 0 && x < 1 && atomic_load(&h_val[0]) > 0) gfx_fill(20 + (int)(384 * x), top + 18, 2, h - 18, gfx_mix(PAN, HOT, .3f + .7f * atomic_load(&h_sure))); }       /* fainter for a high note, which hardly shows them */
        int x = 22; for (int i = 0; i < PN_VOICES; i++) { float hz = atomic_load(&h_hz[i]); if (hz > 0) { nname(hz, a); txt(x, top + 2, a, INK); x += 94; } } if (x == 22) txt(22, top + 2, "Listening", DIM);
        const float sure = atomic_load(&h_sure), now = atomic_load(&fx.sib); hiss = now > hiss ? now : hiss * .8f;       /* an s is over sooner than it can be seen */
        for (int i = 0; i < 8; i++) { const int cx = 418 + 71 * (i % 3), cy = top + 27 * (i / 3); const float v = i < 6 ? atomic_load(&h_val[i]) : i == 6 ? hiss : atomic_load(&h_val[0]) > 0 ? 1 - atomic_load(&fx.mute) : 0, d = i == 4 || i == 5 ? .25f + .75f * sure : 1; txt(cx, cy, vn[i], gfx_mix(BG, DIM, .3f + .7f * d)); gfx_fill(cx, cy + 20, 64, 4, PAN); gfx_fill(cx, cy + 20, (int)(64 * v), 4, gfx_mix(PAN, i == 4 || i == 5 ? HOT : ACC, d)); }}       /* the formants pale where they can't be told */
    else { snprintf(t, sizeof t, midi_count() ? "Playing from: %.40s" : "Plug a wind controller or keyboard into the top port", midi_name()); txt(16, 72, t, SDL_GetTicks() - atomic_load(&m_on) < 200 ? INK : DIM); }
}
/* the way the sound goes, drawn under the routing's settings */
static void box(int x, int y, const char *top, const char *name, int on) { const uint32_t c = top[0] == 'B' ? OF_B : ACC; gfx_fill(x, y, 176, 40, on ? c : 0x506065); gfx_fill(x + 2, y + 2, 172, 36, BG); txt(x + 10, y + 11, top, on ? c : DIM); txt(x + 28, y + 11, name, on ? INK : DIM); }
static void wire(int x0, int y0, int x1, int y1, uint32_t c) { int m = (x0 + x1) / 2; gfx_fill(x0, y0, m - x0 + 2, 2, c); gfx_fill(m, y0 < y1 ? y0 : y1, 2, abs(y1 - y0) + 2, c); gfx_fill(m, y1, x1 - m, 2, c); }
static void arrow(int x, int y, int d, uint32_t c) { for (int i = 0; i < 6; i++) gfx_fill(x - i, y + (d > 0 ? -i : i), 2 * i + 2, 1, c); }       /* down (1) or up, its point at x, y */
static void draw_route(int y)
{
    static const char *const sign[FR_KINDS] = {"+", "ring", "AM", "AM", "FM", "FM", "FM", "voc", "voc", "voc", "", ""};
    char na[40], nb[40]; shown(area() == M_HORN ? P_MODEL : P_ENGINE, na); shown(area() == M_HORN ? P_MODEL2 : P_ENGINE2, nb); const int a = place_at(0), b = place_at(1), q = g(P_ROUTE), z = routed(), ya = y + 4, yb = y + 74; char t[90];
    txt(16, y + 49, "You", INK); box(110, ya, "A", na, 1); box(110, yb, "B", nb, b && b != a); const uint32_t c = 0x3d6d68;
    if (z != FR_B_IN_A) wire(52, y + 57, 110, ya + 19, c); if (z != FR_A_IN_B && b) wire(52, y + 57, 110, yb + 19, c);
    if (z == FR_A_IN_B || z == FR_B_IN_A) { int dn = z == FR_A_IN_B; gfx_fill(197, ya + 40, 3, 30, HOT); arrow(198, dn ? yb - 1 : ya + 40, dn ? 1 : -1, HOT); int o = dn ? yb : ya; wire(286, o + 19, 520, y + 57, ACC); if (g(P_XPLAIN) > 0) wire(286, (dn ? ya : yb) + 19, 520, y + 57, c); }
    else { int bw = 64, x = 380; gfx_fill(x, y + 39, bw, 38, z ? HOT : ACC); gfx_fill(x + 2, y + 41, bw - 4, 34, BG); txt(x + (bw - gfx_text_w(sign[z], FONT_SMALL)) / 2, y + 49, sign[z], z ? HOT : ACC); wire(286, ya + 19, x, y + 52, z == FR_A_AM_B || z == FR_A_FM_B || z == FR_A_VOC_B ? HOT : ACC); if (b && b != a) wire(286, yb + 19, x, y + 64, z == FR_B_AM_A || z == FR_B_FM_A || z == FR_B_VOC_A ? HOT : ACC); gfx_fill(x + bw, y + 57, 520 - x - bw, 2, ACC);
        if (z == FR_YOU_VOC) { gfx_fill(30, y + 68, 2, 60, HOT); gfx_fill(30, y + 128, 382, 2, HOT); gfx_fill(412, y + 77, 2, 53, HOT); arrow(412, y + 77, -1, HOT); }
        if (z == FR_CROSS) { gfx_fill(160, ya + 40, 2, 30, HOT); arrow(160, yb - 1, 1, HOT); gfx_fill(234, ya + 40, 2, 30, HOT); arrow(234, ya + 40, -1, HOT); } }
    txt(528, y + 49, "Out", INK);
    if (!b || a == b) txt(300, y + 104, b ? "Two synths share one place." : "Choose engine B first.", HOT); else if (z != q && a != FL_FILT && b != FL_FILT) txt(300, y + 104, (q == FR_A_IN_B ? b : a) >= FL_INST ? "That one has no way in." : area() == M_HORN ? "B is made of A already." : "The vocoder is on the synth already.", HOT);
    else if (z == FR_YOU_VOC) txt(428, y + 104, "You speak through both", DIM); else { static const char *const say_[FR_KINDS] = {"Side by side", "Sums and differences", "A shakes B's loudness", "B shakes A's loudness", "A bends B", "B bends A", "Each bends the other", "A speaks through B", "B speaks through A", "You speak through both", "A goes through B", "B goes through A"}; snprintf(t, sizeof t, "%s", say_[z]); txt(300, y + 104, t, DIM); }
}
/* a page's icon, 48 by 48 at x, y */
static void icon(const char *n, int x, int y, uint32_t c)
{
#define L(a, b, d, e) gfx_line(x + (a), y + (b), x + (d), y + (e), 3, c)
#define O(a, b, r) gfx_disc(x + (a), y + (b), r, c)
    if (!strcmp(n, "SOUND") || !n[1]) { static const float h[] = {14, 24, 40, 30, 18, 34, 12}; for (int i = 0; i < 7; i++) L(3 + 7 * i, 24 - h[i] / 2, 3 + 7 * i, 24 + h[i] / 2); }
    else if (!strcmp(n, "SCALE")) { for (int i = 0; i < 5; i++) gfx_fill(x + 2 + 9 * i, y + 38 - 8 * i, 8, 8 + 8 * i, c); }
    else if (!strcmp(n, "MIDI")) { gfx_ring(x + 24, y + 24, 22, 3, c); for (int i = 0; i < 5; i++) { float a = 3.14159f * (i + 4) / 4 - 3.14159f; O(24 - 12 * cosf(a - 3.14159f), 24 - 12 * sinf(a - 3.14159f) * -1, 2.8f); } gfx_fill(x + 20, y + 40, 8, 6, c); }
    else if (!strcmp(n, "SETUP")) { static const int k[] = {32, 14, 26}; for (int i = 0; i < 3; i++) { L(4, 10 + 14 * i, 44, 10 + 14 * i); O(k[i], 10 + 14 * i, 5.5f); } }
    else if (!strcmp(n, "MIX") || !strcmp(n, "ENGINES")) { static const int k[] = {30, 12, 22, 36}; for (int i = 0; i < 4; i++) { L(6 + 12 * i, 4, 6 + 12 * i, 44); gfx_fill(x + 1 + 12 * i, y + k[i] - 3, 11, 7, c); } }
    else if (!strcmp(n, "ROUTING")) { O(8, 10, 7); O(8, 38, 7); O(40, 24, 7); L(8, 10, 40, 24); L(8, 38, 40, 24); }
    else if (!strcmp(n, "NOTES") || !strcmp(n, "PLAYING")) { O(12, 38, 7); O(36, 32, 7); L(17, 38, 17, 10); L(41, 32, 41, 4); L(17, 10, 41, 4); L(17, 16, 41, 10); }
    else if (!strcmp(n, "RESYNTH")) { static const int h[] = {40, 28, 34, 16, 22, 10, 6}; for (int i = 0; i < 7; i++) gfx_fill(x + 1 + 7 * i, y + 45 - h[i], 4, h[i], c); }
    else if (!strcmp(n, "OSC") || !strcmp(n, "TONE")) { for (int i = 0; i < 15; i++) { float a = i / 15.f, b = (i + 1) / 15.f; L(2 + 44 * a, 24 - 17 * sinf(6.2832f * a), 2 + 44 * b, 24 - 17 * sinf(6.2832f * b)); } }
    else if (!strcmp(n, "FILTER") || !strcmp(n, "VCF")) { L(2, 24, 20, 24); L(20, 24, 28, 9); L(28, 9, 33, 22); L(33, 22, 45, 44); }
    else if (!strcmp(n, "VOICE")) { gfx_ring(x + 15, y + 24, 13, 3, c); gfx_fill(x + 2, y + 23, 26, 3, c); for (int i = 0; i < 3; i++) L(33, 14 + 10 * i, 46 - 3 * (i != 1), 9 + 15 * i); }
    else if (!strcmp(n, "DRIVE")) { L(2, 24, 6, 24); L(6, 24, 10, 8); L(10, 8, 22, 8); L(22, 8, 27, 40); L(27, 40, 39, 40); L(39, 40, 43, 24); L(43, 24, 47, 24); }
    else if (!strcmp(n, "ENV")) { L(2, 44, 13, 5); L(13, 5, 22, 22); L(22, 22, 35, 22); L(35, 22, 46, 44); }
    else if (!strcmp(n, "LFOS")) { gfx_ring(x + 24, y + 24, 21, 3, c); for (int i = 0; i < 12; i++) { float a = i / 12.f, b = (i + 1) / 12.f; L(10 + 28 * a, 24 - 9 * sinf(6.2832f * a), 10 + 28 * b, 24 - 9 * sinf(6.2832f * b)); } }
    else if (!strcmp(n, "OCTAVES")) { for (int i = 0; i < 3; i++) { L(4 + 7 * i, 8 + 14 * i, 44 - 7 * i, 8 + 14 * i); } L(24, 8, 24, 44); L(16, 36, 24, 44); L(32, 36, 24, 44); }
    else if (!strcmp(n, "SUSTAIN")) { for (int i = 0; i < 3; i++) { L(3 + 9 * i, 44 - 10 * i, 9 + 9 * i, 10 + 9 * i); L(9 + 9 * i, 10 + 9 * i, 45, 40 + 2 * i); } }
    else if (!strcmp(n, "STRINGS")) { for (int i = 0; i < 5; i++) L(6 + 9 * i, 4 + 3 * i, 6 + 9 * i, 44); gfx_fill(x + 2, y + 32, 44, 4, c); L(3, 3, 45, 17); }
    else if (!strcmp(n, "SMEAR")) { O(8, 24, 6); for (int i = 0; i < 5; i++) L(16, 24 + (i - 2) * 3, 46, 24 + (i - 2) * 9); }
    else if (!strcmp(n, "DRONE")) { for (int i = 0; i < 3; i++) for (int q = 0; q < 8; q++) { float a = q / 8.f, b = (q + 1) / 8.f; L(2 + 44 * a, 12 + 12 * i - 3 * sinf(6.2832f * a + i), 2 + 44 * b, 12 + 12 * i - 3 * sinf(6.2832f * b + i)); } }
    else if (!strcmp(n, "FLEX")) { for (int i = 0; i < 14; i++) { const float a = i / 14.f, b = (i + 1) / 14.f; L(4 + 40 * a, 20 - 14 * sinf(28 * a * a * a) * (1 - .3f * a), 4 + 40 * b, 20 - 14 * sinf(28 * b * b * b) * (1 - .3f * b)); } L(4, 42, 44, 42); L(4, 42, 10, 37); L(4, 42, 10, 47); L(44, 42, 38, 37); L(44, 42, 38, 47); }
    else if (!strcmp(n, "SHRED")) { static const int h[] = {34, 14, 26, 40, 10, 30}; for (int i = 0; i < 6; i++) gfx_fill(x + 1 + 8 * i, y + 24 - h[i] / 2 + (i & 1 ? 5 : -3), 6, h[i], c); }
    else if (!strcmp(n, "GRAINS")) { static const int8_t p[][3] = {{8, 12, 4}, {20, 6, 2}, {30, 14, 5}, {42, 8, 3}, {14, 26, 3}, {25, 29, 4}, {38, 27, 2}, {6, 40, 2}, {17, 41, 5}, {31, 42, 2}, {41, 40, 4}}; for (int i = 0; i < 11; i++) O(p[i][0], p[i][1], p[i][2]); }
#undef L
#undef O
}
static const char *page_about(const char *n)
{
    static const char *const t[][2] = {{"SOUND", "The sound itself."}, {"A", "Engine A: its own settings."}, {"B", "Engine B: its own settings."}, {"ENGINES", "What plays: one engine or two, and how loud."}, {"TONE", "Brightness, breath, dirt, vibrato and space."}, {"PLAYING", "Slurs, portamento and the bend range."}, {"SCALE", "Key, scale and tuning."}, {"MIDI", "Notes and controllers, in and out."}, {"SETUP", "Calibrate the mic and what it hears. Phrases."}, {"MIX", "The two engines, ready-made sounds, and how loud each is."}, {"ROUTING", "What engines A and B do to each other: ring, AM, FM, vocoder."}, {"VOICE", "S sounds: how readily heard, how soft, and in the vocoder."}, {"NOTES", "Who plays, chords, harmony, portamento, key."}, {"RESYNTH", "Your sound from its partials: pitch, formants, octaves under."}, {"OSC", "The synth's waveforms, FM and folding."}, {"FILTER", "Drive, filter, attack and release."}, {"ENV", "The filter's envelope, and the envelope follower."}, {"LFOS", "Eight LFOs: speed, amount, sync. Each to any setting."}, {"VCF", "The filter the other engine goes through, and its envelope."}, {"DRIVE", "Drive before the filter or after it: soft, or a preamp."}, {"OCTAVES", "One, two, three octaves down, and two shifted voices. Quick."}, {"GRAINS", "Grain length, density, crossfade, spread, pitch and octaves."}, {"SUSTAIN", "How long each note goes on, and how it opens and darkens."}, {"STRINGS", "What rings beside you: tuning, length, buzz."}, {"SMEAR", "How much slower, how blurred, how long."}, {"DRONE", "When a held note becomes the drone, and how it moves."}, {"SHRED", "Steps of the beat: backwards, repeated, octaves, gaps."}, {"FLEX", "A phrase (F1): its time, pitch and formants, each by itself."}};
    for (unsigned i = 0; i < sizeof t / sizeof *t; i++) if (!strcmp(n, t[i][0])) return t[i][1]; return "";
}
static void draw_tiles(int mode, int y0)
{
    int n = 0; tiles_n = 0; for (int i = 0; i < PAGES; i++) tiles_n += has(mode, i); const int wd = TILES > 6 ? 86 : 99, to = TILES > 6 ? 89 : 103, x0 = TILES > 6 ? 10 : 12;
    for (int i = 0; i < PAGES; i++) { if (!has(mode, i)) continue; const char *nm = pname(mode, i); int on = i == page[mode], x = x0 + to * (n % TILES), y = y0 + 6 + 122 * (n / TILES); n++;
        const uint32_t own_ = is_b(mode, i) ? OF_B : ACC; gfx_fill(x, y, wd, 116, on ? own_ : PAN); if (on) gfx_fill(x + 3, y + 3, wd - 6, 110, 0x2c4047); icon(pages[mode][i].name, x + (wd - 47) / 2, y + 20, own_ == OF_B ? on ? OF_B : 0x8f82b8 : on ? ACC : 0x7f9d98); txt(x + (wd - gfx_text_w(nm, FONT_SMALL)) / 2, y + 86, nm, on ? INK : DIM); }
    txt(16, y0 + 6 + 122 * ((n + TILES - 1) / TILES) + 4, page_about(pages[mode][page[mode]].name), INK);
}
/* the top again, but only the rows that came out different go to the screen */
static void again_top(int mode, int y0)
{
    static uint32_t old[W * 160]; static int was; if (y0 != was) was = y0, old[0] = 0, memset(old, 0xff, sizeof old); draw_top(mode, y0); int a = 0, b = y0; while (a < b && !memcmp(old + W * a, fb + W * a, W * 4)) a++; while (b > a && !memcmp(old + W * (b - 1), fb + W * (b - 1), W * 4)) b--; if (b > a) memcpy(old + W * a, fb + W * a, W * 4 * (b - a)), touched(a, b);
}
/* all eight, as they move */
static void draw_lfos(int x0, int y)
{
    char t[80]; gfx_fill(x0, y, W - x0, 164, BG); for (int i = 0; i < LFOS; i++) { const int x = x0 + 133 * (i % 4), q = y + 82 * (i / 4), on = i == (int)g(P_LFO) - 1, id = atomic_load(&lfo[i].to), kind = atomic_load(&lfo[i].f[3]); int any = id >= 0; for (int k = 0; k < P_N && !any; k++) any = atomic_load(&mv_by[k]) == MV_LFO + i;
        gfx_fill(x, q, 130, 79, on ? 0x2c4047 : PAN); if (on) gfx_fill(x, q, 130, 3, ACC); const char *to = id < 0 ? any ? "Moved by" : "-" : l_goes(id), *only = strstr(to, ": "); snprintf(t, sizeof t, "%d %s", i + 1, id >= P_N && only ? only + 2 : to); t[13] = 0; txt(x + 6, q + 4, t, any ? on ? INK : 0xb4c0c0 : 0x506065);
        const float am = id < 0 ? 1 : atomic_load(&lfo[i].f[0]), at = atomic_load(&lfo[i].at); const unsigned turn = atomic_load(&lfo[i].turn); gfx_fill(x + 6, q + 50, 118, 1, 0x3a4a4f); draw_wave(x + 6, q + 27, 116, 46, kind, am, turn, any ? ACC : 0x506065);
        if (any) { int z = x + 6 + (int)(116 * at / (kind >= LW_STEPS ? 4 : 1)); gfx_disc(z + 1, q + 51 - 22 * am * l_wave(kind, at, turn), 5, HOT); } }
    touched(y, y + 164);
}
static void draw_pages(int mode, int y0, const char *foot)
{
    gfx_fill(0, y0, W, H - y0, BG); touched(y0, H); char t[96], a[40];
    if (!has(mode, page[mode])) page[mode] = 0; if (tiles[mode]) { draw_tiles(mode, y0); gfx_fill(0, H - 34, W, 34, PAN); txt(16, H - 26, foot, DIM); upd_draw(INK, DIM, ACC, BG); return; }
    const Page *p = here(); int wide = 0; for (int i = 0; i < PAGES; i++) if (has(mode, i)) wide += (int)strlen(pname(mode, i)) * 9 + 14; const int pad = wide > 624 ? 6 : 12; for (int i = 0, x = pad > 6 ? 12 : 4; i < PAGES && pages[mode][i].name; i++) { if (!has(mode, i)) continue; const char *nm = pname(mode, i); int w = (int)strlen(nm) * 9 + pad; const int at_ = i == page[mode] && heads[mode]; if (i == page[mode]) gfx_fill(x, y0, w, 24, at_ ? is_b(mode, i) ? OF_B : ACC : 0x2c4047); txt(x + pad / 2, y0 + 3, nm, at_ ? BG : is_b(mode, i) ? i == page[mode] ? OF_B : 0x7d73a0 : i == page[mode] ? ACC : DIM); x += w + (pad > 6 ? 2 : 0); }
    /* two rows of upright sliders */
    int n = rows(p), c = curs[mode][page[mode]]; const int h = 162, y1 = y0 + 28; for (int i = 0; i < n && i < 2 * CELLS; i++) cell(10 + 89 * (i % CELLS), y1 + (h + 4) * (i / CELLS), h, p->row[i], i == c && !heads[mode], in_use(p->row[i]));
    if (p->row[0] == P_LFO) draw_lfos(99, y1 + h + 6); if (p->row[0] == P_ROUTE) draw_route(y1 + h + 10);
    if (heads[mode]) { txt(16, y1 + 2 * (h + 4) - 1, pname(mode, page[mode]), ACC); txt(16, y1 + 2 * (h + 4) + 17, page_about(pages[mode][page[mode]].name), DIM); }
    else { int k = p->row[c]; const char *nm = k == P_MODE ? "What it does" : title(k), *w = about(k); shown(k, a); snprintf(t, sizeof t, "%c%s: %s", nm[0] >= 'a' && nm[0] <= 'z' ? nm[0] - 32 : nm[0], nm + 1, a); txt(16, y1 + 2 * (h + 4) - 1, t, in_use(k) ? ACC : DIM); snprintf(t, sizeof t, "%.67s", w); if (strlen(w) > 67) { char *q = strrchr(t, ' '); if (q) strcpy(q, " ..."); } txt(16, y1 + 2 * (h + 4) + 17, t, DIM); }
    gfx_fill(0, H - 34, W, 34, PAN); txt(16, H - 26, foot, DIM);
    if (pop) { int k = p->row[c]; const char *nm = title(k); draw_pop(k, k == P_MODE ? "What it does" : nm); }
    upd_draw(INK, DIM, ACC, BG);
}
static uint32_t mix(uint32_t h, const void *p, int n) { const uint8_t *b = p; while (n--) h = (h ^ *b++) * 16777619u; return h; }
/* brickio's audio pop-up, over the page */
static void uap_f(int x, int y, int w, int h, unsigned c, void *u) { (void)u; gfx_fill(x, y, w, h, c); }
static void uap_t(int x, int y, const char *s, unsigned c, void *u) { (void)u; txt(x, y, s, c); }
static UapDraw *looks(void) { static UapDraw d = {.fill = uap_f, .text = uap_t, .lh = 26, .box = BG, .frame = ACC, .title = ACC, .fg = INK, .dim = DIM, .sel = 0x2c4047, .accent = ACC, .warn = HOT}; d.cw = gfx_text_w("M", FONT_SMALL); return &d; }
static void draw_audio(void) { uap_draw(looks(), 0, 0, W, H); }
static int pre_open, pre_naming; static void draw_presets(void);
#define SEL_HOLD 1100              /* ms: well over a slow tap, which goes back. From SEL_SAYS on, the foot says what is coming */
#define SEL_SAYS 400
static Uint32 sel_at;            /* SELECT went down then */
static int uap_new;              /* a button has changed it */
static void draw(void)
{
    static int open, age; if (uap_is_open() || pre_open || open) { if (open == (uap_is_open() | pre_open << 1) && !uap_new && !all && ++age < 10) return; age = uap_new = 0; open = uap_is_open() | pre_open << 1; all = 1; }      /* its figures five times a second */
    static uint32_t was; static int turn, last = -1; int mode = g(P_MODE), y0 = !tiles[mode] ? PAGE_Y : mode ? 156 : 98; const char *foot = sel_at && SDL_GetTicks() - sel_at > SEL_SAYS ? "Let go: back.   Keep holding: presets" : note[0] && SDL_GetTicks() - note_t < 4000 ? note : tiles[mode] ? mode ? "A open  R1 synth  F1 phrase  SELECT hold: presets  MENU hold: audio" : "A open  R1 mic  SELECT hold: presets  MENU hold: audio" : heads[mode] ? "Left, right: section   Down or A: its settings   SELECT back" : "X up  B down  L2 fine  L2+Y usual  A details  SELECT back";
    uint32_t h = 2166136261u; for (int i = 0; i < P_N; i++) { float v = g(i); h = mix(h, &v, 4); } for (int i = 0; i < P_N; i++) { int by = atomic_load(&mv_by[i]); float v = atomic_load(&mv_far[i]); h = mix(h, &by, 4); h = mix(h, &v, 4); } { for (int i = 0; i < LFOS; i++) { int q = atomic_load(&lfo[i].to); h = mix(h, &q, 4); for (int k = 0; k < 5; k++) { float v = atomic_load(&lfo[i].f[k]); h = mix(h, &v, 4); } } int q = (int)(atomic_load(&tempo_now) * 2); h = mix(h, &q, 4); } int st[] = {cal > CAL_OFF && cal < CAL_DONE ? (int)(SDL_GetTicks() - cal_t) / 1000 + 10 * cal : cal, tiles[mode], heads[mode], pop, pop_at, page[mode], curs[mode][page[mode]], atomic_load(&phrase_is), is_dm(atomic_load(&from_dev)), upd_box()}; h = mix(h, st, sizeof st); h = mix(h, foot, strlen(foot)); h = mix(h, to_name, strlen(to_name));
    if (all || h != was || mode != last) draw_pages(mode, y0, foot), was = h, turn = 0;
    if (all || calm || !(turn++ & 1) || mode != last) { again_top(mode, y0); if (!tiles[mode] && !pop && !strcmp(pages[mode][page[mode]].name, "LFOS")) draw_lfos(99, y0 + 28 + 162 + 6); }
    if (pre_open) draw_presets(); if (uap_is_open()) draw_audio();
    last = mode;
}
static int dirty, announce; static Uint32 dirty_t;
static void look_ports(void)       /* the chosen port by its name: numbers move when something is unplugged */
{
    static unsigned gen = ~0u; static int cnt = -1, was = -9, so = -1; unsigned q = midi_ports_gen(); int n = midi_count(), d = -1; char nm[40];
    if (to_name[0]) { d = -2; for (int i = 0; i < n; i++) if (midi_port_name(i, nm, sizeof nm) && !strcmp(nm, to_name)) { d = i; break; } }
    if (d != was || q != gen || n != cnt || (int)g(P_OUT) != so) { if (so == S_MPE && (int)g(P_OUT) != so) { pthread_mutex_lock(&txm); pe_off(&mpe, tx, 0); pthread_mutex_unlock(&txm); } if (q != gen) atomic_store(&from_dev, -1); { unsigned b = 0; const char *as = getenv("PN_DM48"); for (int i = 0; i < n && i < 32; i++) if (midi_port_name(i, nm, sizeof nm) && (pz_is_dm48(nm) || (as && atoi(as) == i))) b |= 1u << i; atomic_store(&dm48, b); }
        { unsigned c = 0, k = 0; const char *ac = getenv("PN_NANOKONTROL"), *ak = getenv("PN_NANOKEY"); for (int i = 0; i < n && i < 32; i++) { int named = midi_port_name(i, nm, sizeof nm); if ((named && strcasestr(nm, "nanokontrol")) || (ac && atoi(ac) == i)) c |= 1u << i; else if ((named && strcasestr(nm, "nanokey")) || (ak && atoi(ak) == i)) k |= 1u << i; } atomic_store(&nano_ctl, c); atomic_store(&nano_key, k); }       /* PN_DM48: tests, whose ports have no names */ atomic_store(&to_dev, d); was = d; gen = q; cnt = n; so = g(P_OUT); announce = so == S_MPE; }
    if (announce && n) { announce = 0; pthread_mutex_lock(&txm); pe_announce(tx, 0); pthread_mutex_unlock(&txm); }
}
static void next_port(int d) { int n = midi_count(), at = 0; char nm[40]; for (int i = 0; i < n; i++) if (to_name[0] && midi_port_name(i, nm, sizeof nm) && !strcmp(nm, to_name)) at = i + 1; at = (at + d + n + 1) % (n + 1); pthread_mutex_lock(&txm); pe_off(&mpe, tx, 0); pthread_mutex_unlock(&txm); if (!at || !midi_port_name(at - 1, to_name, sizeof to_name)) to_name[0] = 0; dirty = 1; dirty_t = SDL_GetTicks(); }
static void a_sound(int n)            /* everything of the synthesis to its usual place, then what this sound has of its own */
{
    for (int k = P_OWN; k < P_N; k++) if ((k < P_PLAYER || (k >= P_MORE && (k < P_CAL || k > P_MARKS) && (k < P_LFO || k > P_TEMPO) && k != P_MODEL2 && k != P_LEVEL2)) && k != P_SOUND && k != P_FROM && k != P_CHORDS && !(k >= P_CC1 && k <= P_CC6) && k != P_CC7 && k != P_SREADY && k != P_BSCALE) atomic_store(&val[k], par[k].def), atomic_store(&mv_by[k], 0);
    for (int k = 0; k < 16 && sounds[n].set[k].p; k++) atomic_store(&val[sounds[n].set[k].p], sounds[n].set[k].v);
    lfo_usual(); int solo = n == 5 || n == 16;      /* acid wire, crushed bass */
    { const int e[5] = {solo ? E_MONO : E_POLY, E_VOC, E_RESYN, E_GRAINS, E_OCT}; int c = 0; atomic_store(&val[P_ENGINE2], E_NONE); for (int k = 0; k < 5 && c < 2; k++) if (g(e[k] == E_OCT ? P_OCT : e[k] == E_VOC ? P_VOC : e[k] == E_RESYN ? P_RESYN : e[k] == E_GRAINS ? P_TEX : P_SYNTH) > 0) atomic_store(&val[c++ ? P_ENGINE2 : P_ENGINE], e[k]); }
    if (n >= SOUNDS - 2) atomic_store(&val[n == SOUNDS - 1 ? P_ENGINE2 : P_ENGINE], E_FILT);        /* its last two */
    if (n == 1) atomic_store(&mv_by[P_FOLD], MV_LOUD), atomic_store(&mv_far[P_FOLD], .5f);
    if (n == 3) atomic_store(&mv_by[P_FEEDBACK], MV_ROUGH), atomic_store(&mv_far[P_FEEDBACK], .8f);
    if (n == 11) atomic_store(&mv_by[P_YCUT], MV_WAVE), atomic_store(&mv_far[P_YCUT], .3f);
}
static void own_first(void) { for (int m = 0; m < PX_KINDS; m++) { for (int i = 0; i < 4; i++) atomic_store(&own[m][i], px_kind[m].set[i].at); atomic_store(&own[m][4], px_kind[m].tail); } }
static int phr_want = -1;        /* the one to play, once the audio has let go of the last */
static void set(int i, float v) { if (i == P_MODEL2 && v > PW_ALL) { int l = v > PW_ALL + 3 ? P_WSUS + (int)v - PW_ALL - 4 : v > PW_ALL + 2 ? P_FILT : v > PW_ALL + 1 ? P_OCT : P_TEX; if (g(l) < .05f) atomic_store(&val[l], .7f); } if (i == P_SOUND && v >= 1 && v <= par[i].hi) a_sound(v); if ((i == P_ENGINE || i == P_ENGINE2) && v >= 1 && v <= par[i].hi) { float was = g(i); atomic_store(&val[i], v); int l = layer_at(i == P_ENGINE2); atomic_store(&val[i], was); if (g(l) < .05f) atomic_store(&val[l], .7f); } v = v < par[i].lo ? par[i].lo : v > par[i].hi ? par[i].hi : v; if (i == P_SAVED) { if (v > nphr) v = nphr; atomic_store(&val[i], v); phr_want = v; return; } if (i == P_LTO && v >= l_ids_n) v = l_ids_n - 1; if (i == P_TUNE && v >= pt_count()) v = pt_count() - 1; if (i == P_MODE && (int)g(P_MODE) != M_HORN && v < 1) v = 1; if (i == P_OUT && (int)g(P_MODE) == M_HORN && v > S_ONE) v = S_ONE;
    if (i == P_KSHAPE) { int m = g(P_KMODEL), w = v, d = w >= pl_shape(m, g(i)) ? 1 : -1; while (w >= 0 && w < PS_N && pl_shape(m, w) != w) w += d; if (w < 0 || w >= PS_N) return; v = w; }        /* only those the model has */
    if ((i >= P_CC1 && i <= P_CC6) || i == P_CC7) while (v == 6 || v == 38 || (v >= 96 && v <= 101)) v += v > g(i) ? 1 : -1;        /* set-up, not controls */
    atomic_store(&val[i], v); if (i >= P_H1 && i <= P_HTAIL && own_of >= 0) atomic_store(&own[own_of][i - P_H1], v); if (i == P_LTO) atomic_store(&lfo[(int)g(P_LFO) - 1].to, l_ids[(int)v < l_ids_n ? (int)v : 0]); if (i >= P_LAMT && i <= P_LPHASE) atomic_store(&lfo[(int)g(P_LFO) - 1].f[i - P_LAMT], v); dirty = 1; dirty_t = SDL_GetTicks(); }
static void own_write(FILE *f, int m) { fprintf(f, "%s=%g %g %g %g %g\n", px_kind[m].name, atomic_load(&own[m][0]), atomic_load(&own[m][1]), atomic_load(&own[m][2]), atomic_load(&own[m][3]), atomic_load(&own[m][4])); }
static void lfo_write(FILE *f, int n) { int id = atomic_load(&lfo[n].to); fprintf(f, "LFO %d=%g %g %g %g %g %s\n", n + 1, atomic_load(&lfo[n].f[0]), atomic_load(&lfo[n].f[1]), atomic_load(&lfo[n].f[2]), atomic_load(&lfo[n].f[3]), atomic_load(&lfo[n].f[4]), id < 0 ? "-" : id < P_N ? par[id].name : (char[4]){id - P_N < 5 ? 'A' : 'B', '1' + (id - P_N) % 5, 0}); }
static int settings_to(const char *tmp, const char *path) { FILE *f = fopen(tmp, "w"); if (!f) return 0; for (int i = 0; i < P_N; i++) if (i != P_PORT && i != P_TUNE && i != P_SAVED && !(i >= P_H1 && i <= P_HTAIL) && !(i >= P_LFO && i <= P_LPHASE)) fprintf(f, "%s=%g\n", par[i].name, g(i)); for (int i = 0; i < P_N; i++) if (atomic_load(&mv_by[i])) fprintf(f, "%s moved by=%d %g\n", par[i].name, atomic_load(&mv_by[i]), atomic_load(&mv_far[i])); for (int m = 0; m < PX_KINDS; m++) own_write(f, m); for (int m = 0; m < LFOS; m++) lfo_write(f, m); fprintf(f, "Port=%s\nTuning=%s\n", to_name, pt_name(g(P_TUNE))); for (int m = 0; m < 3; m++) { fprintf(f, "Place %d=%d %d", m, tiles[m], page[m]); for (int i = 0; i < PAGES; i++) fprintf(f, " %d", curs[m][i]); fputc('\n', f); } int ok = !fflush(f) && !fsync(fileno(f)); ok &= !fclose(f); return ok && !rename(tmp, path); }
static void save(void) { settings_to("pneuma.new", "pneuma.txt"); dirty = 0; }
/* a phrase just recorded: to the card on a thread of its own, from a copy, so that nothing waits for it */
typedef struct { int n; char name[64]; float x[]; } Kept;
static void *phr_write(void *u) { Kept *k = u; nice(10); struct sched_param sp = {0}; pthread_setschedparam(pthread_self(), SCHED_OTHER, &sp); char p[90]; snprintf(p, sizeof p, "phrases/%s.wav", k->name); int ok = wav_write(p, k->x, k->n); snprintf(phr_name, sizeof phr_name, "%s", k->name); atomic_store(&phr_done, ok ? 1 : -1); free(k); return NULL; }
static void phr_keep(void)
{
    static char used[80], t[80]; int n = atomic_load(&tape.len), no = 1; if (atomic_exchange(&phr_busy, 1)) return;
    mkdir("phrases", 0755); for (; no <= SAVED; no++) { snprintf(used, sizeof used, "phrases/phrase %03d.wav", no); if (access(used, F_OK)) { snprintf(used, sizeof used, "phrases/phrase %03d.txt", no); if (access(used, F_OK)) break; } }
    Kept *k = no <= SAVED ? malloc(sizeof *k + n * sizeof(float)) : NULL; pthread_t th; if (!k) { atomic_store(&phr_done, -1); return; }
    k->n = n; snprintf(k->name, sizeof k->name, "phrase %03d", no); memcpy(k->x, tape.buf, n * sizeof(float)); snprintf(t, sizeof t, "phrases/phrase %03d.new", no); settings_to(t, used);
    if (pthread_create(&th, NULL, phr_write, k)) free(k), atomic_store(&phr_done, -1); else pthread_detach(th);
}
/* the phrase made ready for pn_flex, once something is asked of it: on a thread of its own, and what nobody plays any more is let go */
static void *flex_work(void *u) { FlexTake *k = u; nice(10); struct sched_param sp = {0}; pthread_setschedparam(pthread_self(), SCHED_OTHER, &sp); Uint32 a = SDL_GetTicks(); flex_make(k); if (!atomic_load(&k->drop)) perf_log("FLEX", "%.1f s of phrase made ready in %.1f s, %s; %d%% of it one note at a time", k->n / 48000.f, (SDL_GetTicks() - a) / 1000.f, k->kind ? "grainy" : "detailed", (int)(100 * k->one)); atomic_store(&k->done, 1); return NULL; }
static void flexes(void)               /* once a frame */
{
    static FlexTake *old[8], *now; static unsigned of; static int kind; FlexTake *q = atomic_load(&flex.gone); if (q) { int i = 0; while (i < 8 && old[i]) i++; if (i < 8) old[i] = q, atomic_store(&flex.gone, NULL); }
    for (int i = 0; i < 8; i++) if (old[i]) { atomic_store(&old[i]->drop, 1); if (atomic_load(&old[i]->done)) flex_free(old[i]), old[i] = NULL; }
    const unsigned no = atomic_load(&tape.takes); const int k = g(P_ZKIND); if (atomic_load(&tape.state) != TP_PLAY || !no) return;
    const FlexSet z = {.time = g(P_ZTIME), .pitch = g(P_ZPITCH), .formant = g(P_ZFORM), .kind = k, .beats = g(P_ZBEATS)}; const int moved_ = atomic_load(&mv_by[P_ZTIME]) || atomic_load(&mv_by[P_ZPITCH]) || atomic_load(&mv_by[P_ZFORM]) || lfo_on(P_ZTIME) != 0 || lfo_on(P_ZPITCH) != 0 || lfo_on(P_ZFORM) != 0;
    if ((now && of == no && kind == k) || (flex_plain(&z) && !moved_)) return;
    int i = 0; while (i < 8 && old[i]) i++; if (i == 8) return; FlexTake *w = atomic_exchange(&flex.next, NULL); if (w) old[i] = w; if (now) atomic_store(&now->drop, 1);       /* one that wasn't taken yet */
    now = flex_new(tape.buf, atomic_load(&tape.len), k); of = no; kind = k; if (!now) return; now->no = no; pthread_t th; if (pthread_create(&th, NULL, flex_work, now)) { flex_free(now); now = NULL; return; } pthread_detach(th); atomic_store(&flex.next, now);
}
static void phrases(void)              /* once a frame */
{
    static int was, mine, which; static float *x; static int n; int st = atomic_load(&tape.state);
    if (was == TP_RECORD && st == TP_PLAY && !mine && g(P_KEEPS) > .5f) phr_keep();
    was = st; int d = atomic_exchange(&phr_done, 0); if (d) { char t[96]; phr_scan(); atomic_store(&phr_busy, 0); if (d > 0) snprintf(t, sizeof t, "Playing it round. Kept as %.40s", phr_name); else strcpy(t, "Playing it round. Couldn't keep it on the card"); say(t); }
    if (phr_want == 0) { tp_stop(&tape); phr_want = -1; }
    else if (phr_want > 0 && phr_want <= nphr) { char p[90], t[96]; if (x && which != phr_want) free(x), x = NULL; if (!x) { which = phr_want; snprintf(p, sizeof p, "phrases/%s", phr[phr_want - 1]); x = wav_read(p, TP_LEN, &n); if (!x || n < 1000) { free(x); x = NULL; phr_want = -1; tp_stop(&tape); say("That file isn't a sound it can read"); return; } }
        mine = 1; if (tp_load(&tape, x, n)) { free(x); x = NULL; phr_want = -1; snprintf(t, sizeof t, "Playing %.60s round", phr[(int)g(P_SAVED) - 1]); say(t); } }
    if (st == TP_LIVE) mine = 0;
}
/* what belongs to a sound, in each area; the rest (ports, gates, MIDI, the phrase) is how things are set up, and no preset touches it */
static int pre_uses;      /* of the preset at hand: 1 the synth, 2 the grains, 4 an instrument. A preset has the settings of the engines it uses, and leaves the others alone */
static int uses_now(void) { return (runs(P_SYNTH) ? 1 : 0) | (runs(P_TEX) ? 2 : 0) | (runs(P_OCT) ? 8 : 0) | (runs(P_FILT) ? 16 : 0) | (runs(P_WSUS) || runs(P_WSTR) || runs(P_WSME) || runs(P_WDRO) || runs(P_WCUT) ? 32 : 0) | (inst_at(0) >= 0 || inst_at(1) >= 0 ? 4 : 0); }
static int of_area(int i, int m)
{
    if (i >= P_ZTIME) return 0;       /* a phrase's own: not the sound it goes through */
    if (i == P_KEY || i == P_NOTES || i == P_TUNE) return m != M_MIC;
    const int tone = (i >= P_BRIGHT && i <= P_SPACE) || i == P_LEVEL || i == P_LEVEL2 || (i >= P_H1 && i <= P_HRUB), synth = (i >= P_YWAVE && i <= P_YVOICES && i != P_YGLIDE) || (i >= P_YWAVE2 && i <= P_YDRIVE) || (i >= P_WAVE && i <= P_FDECAY) || (i >= P_EATT && i <= P_FDOWN && i != P_FSENS), octs = i >= P_OCT && i < P_LFO, filt = i >= P_FILT && i <= P_VLEVEL, grains = i == P_TEX || i == P_TSYNC || (i >= P_TSIZE && i <= P_TPITCH) || (i >= P_TDENS && i <= P_TSUB3);
    if (m == M_HORN) return i == P_MODEL || i == P_MODEL2 || tone || i == P_SLUR || (i >= P_HGLIDE && i <= P_HONLY) || (i >= P_ROUTE && i <= P_XPLAIN) || i == P_BALANCE || (synth && pre_uses & 1) || (grains && pre_uses & 2) || (octs && pre_uses & 8) || (filt && pre_uses & 16) || (i >= P_WSUS && i <= P_CWIDE && pre_uses & 32);
    if (i == P_CC7 || i == P_SREADY || i == P_BSCALE) return 0; if (m == M_FX && tone) return (pre_uses & 4) > 0; if (i == P_MODEL2 || (i >= P_CAL && i <= P_MARKS) || (i >= P_LFO && i <= P_TEMPO)) return 0;
    if (m == M_MIC) return i >= P_BODY && i <= P_HALL; return i == P_DRONE || i >= P_MORE || (i >= P_OWN && i < P_PLAYER && !(i >= P_CC1 && i <= P_CC6) && i != P_FSENS);
}
static void take_line(char *l, int area)        /* area -1: everything */
{
    char *e = strchr(l, '='); if (!e) return; { static const char *const old[5][2] = {{"CC: throat", "CC: middle"}, {"Glide", "Portamento"}, {"Filter at each note", "Envelope opens filter"}, {"and its fall", "Envelope decay"}, {"X records", "F1 records"}}; for (int k = 0; k < 5; k++) { size_t q = strlen(old[k][0]); if (!strncmp(l, old[k][0], q)) { char t[100]; snprintf(t, sizeof t, "%s%.60s", old[k][1], l + q); strcpy(l, t); e = strchr(l, '='); break; } } } *e = 0; { int m = 0; float x[5]; for (; m < PX_KINDS; m++) if (!strcmp(l, px_kind[m].name)) break; if (m < PX_KINDS) { if (sscanf(e + 1, "%f %f %f %f %f", x, x + 1, x + 2, x + 3, x + 4) == 5) for (int i = 0; i < 5; i++) if (x[i] >= 0 && x[i] <= 1) atomic_store(&own[m][i], x[i]); return; } }
        { int m, v[PAGES + 2], n = 0, u; if (sscanf(l, "Place %d", &m) == 1) { if (area >= 0 || m < 0 || m > 2) return; for (const char *c = e + 1; n < PAGES + 2 && sscanf(c, "%d%n", v + n, &u) == 1; c += u) n++; if (n < PAGES + 2) return; for (int i = 0; i < PAGES + 2; i++) if (v[i] < 0 || v[i] > 23) return; if (v[1] >= PAGES || !pages[m][v[1]].name) return; tiles[m] = v[0] > 0; page[m] = v[1]; for (int i = 0; i < PAGES; i++) { int k = 0; while (pages[m][i].name && pages[m][i].row[k] != END) k++; curs[m][i] = v[i + 2] < k ? v[i + 2] : 0; } return; } }
        { int n; float x[5]; int u = 0; if (sscanf(l, "LFO %d", &n) == 1 && n > 0 && n <= LFOS) { if (sscanf(e + 1, "%f %f %f %f %f %n", x, x + 1, x + 2, x + 3, x + 4, &u) == 5 && u) { for (int i = 0; i < 5; i++) if (x[i] >= par[P_LAMT + i].lo && x[i] <= par[P_LAMT + i].hi) atomic_store(&lfo[n - 1].f[i], x[i]); char *w = e + 1 + u; w[strcspn(w, "\r\n")] = 0; int id = -1; if ((w[0] == 'A' || w[0] == 'B') && w[1] >= '1' && w[1] <= '5' && !w[2]) id = P_N + 5 * (w[0] - 'A') + w[1] - '1'; else for (int i = 0; i < P_N; i++) if (!strcmp(w, par[i].name)) id = i; atomic_store(&lfo[n - 1].to, id); } return; } }
        if (!strcmp(l, "Port")) { if (area >= 0) return; snprintf(to_name, sizeof to_name, "%.*s", (int)strcspn(e + 1, "\r\n"), e + 1); return; } if (!strcmp(l, "Tuning")) { if (area >= 0 && !of_area(P_TUNE, area)) return; e[1 + strcspn(e + 1, "\r\n")] = 0; atomic_store(&val[P_TUNE], pt_find(e + 1)); return; }        /* by name: the file may have changed */
        { char *q = strstr(l, " moved by"); int by; float x; if (q && !q[9]) { *q = 0; for (int i = 0; i < P_N; i++) if ((area < 0 || of_area(i, area)) && movable(i) && !strcmp(l, par[i].name) && sscanf(e + 1, "%d %f", &by, &x) == 2 && by > 0 && by < MV_N && x >= -1 && x <= 1) atomic_store(&mv_by[i], by), atomic_store(&mv_far[i], x); return; } }
        for (int i = 0; i < P_N; i++) if ((area < 0 || of_area(i, area)) && !strcmp(l, par[i].name)) { float v = strtof(e + 1, NULL); if (v >= par[i].lo && v <= par[i].hi) atomic_store(&val[i], v); } }
static void load(void) { for (int i = 0; i < P_N; i++) atomic_store(&val[i], par[i].def); pt_load("tunings.txt"); own_first(); lfo_usual(); FILE *f = fopen("pneuma.txt", "r"); char l[100]; if (!f) return; while (fgets(l, 100, f)) take_line(l, -1); fclose(f); }
/* presets: a folder for each area, a file for each sound. SELECT, held, opens the list */
static const char *const pre_dir[3] = {"presets/wind", "presets/taken apart", "presets/synthesis"}; enum { PRE_MAX = 500, PRE_TOP = 2 };
static char (*pre)[40]; static int npre, pre_open, pre_at[3], pre_sure, pre_naming, pre_new; static char pre_now[3][40]; static float pre_was[P_N], pre_wf[P_N]; static int pre_wb[P_N];
static void pre_scan(void)
{
    if (!pre) pre = malloc(PRE_MAX * sizeof *pre); npre = 0; DIR *d = pre ? opendir(pre_dir[(int)g(P_MODE)]) : NULL; if (!d) return;
    for (struct dirent *e; (e = readdir(d)) && npre < PRE_MAX;) { int l = strlen(e->d_name); if (l > 4 && l < 44 && e->d_name[0] != '.' && !strcasecmp(e->d_name + l - 4, ".txt")) snprintf(pre[npre++], sizeof *pre, "%.*s", l - 4, e->d_name); } closedir(d); qsort(pre, npre, sizeof *pre, by_name);
}
static float pre_own[PX_KINDS][5], pre_lfo[LFOS][5]; static int pre_lto[LFOS];
static void pre_show(void) { int m = g(P_MODE); for (int q = 0; q < PX_KINDS; q++) for (int i = 0; i < 5; i++) pre_own[q][i] = atomic_load(&own[q][i]); for (int q = 0; q < LFOS; q++) { pre_lto[q] = atomic_load(&lfo[q].to); for (int i = 0; i < 5; i++) pre_lfo[q][i] = atomic_load(&lfo[q].f[i]); } mkdir("presets", 0755); mkdir(pre_dir[m], 0755); pre_scan(); pre_open = 1; pre_sure = 0; pop = 0; for (int i = 0; i < P_N; i++) pre_was[i] = g(i), pre_wb[i] = atomic_load(&mv_by[i]), pre_wf[i] = atomic_load(&mv_far[i]); if (pre_at[m] >= npre + PRE_TOP) pre_at[m] = 0; }
static void pre_path(char *p, int n, const char *name) { snprintf(p, n, "%s/%s.txt", pre_dir[(int)g(P_MODE)], name); }
static int pre_write(const char *name)
{
    char p[100], t[110]; int m = g(P_MODE); pre_path(p, sizeof p, name); snprintf(t, sizeof t, "%s.new", p); FILE *f = fopen(t, "w"); if (!f) return 0; pre_uses = uses_now(); for (int k = 0; k < 2; k++) if (own_at(k) >= 0) own_write(f, own_at(k)); if (m != M_MIC) for (int n = 0; n < LFOS; n++) lfo_write(f, n);
    for (int i = 0; i < P_N; i++) if (of_area(i, m) && !(i >= P_H1 && i <= P_HTAIL)) { if (i == P_TUNE) fprintf(f, "Tuning=%s\n", pt_name(g(i))); else fprintf(f, "%s=%g\n", par[i].name, g(i)); if (atomic_load(&mv_by[i])) fprintf(f, "%s moved by=%d %g\n", par[i].name, atomic_load(&mv_by[i]), atomic_load(&mv_far[i])); }
    int ok = !fflush(f) && !fsync(fileno(f)); ok &= !fclose(f); if (!ok || rename(t, p)) { unlink(t); return 0; } snprintf(pre_now[m], sizeof *pre_now, "%.39s", name); return 1;
}
static void pre_changed(void) { own_of = -1; dirty = 1; dirty_t = SDL_GetTicks(); }
static int pre_read(const char *name)
{
    char p[100], l[100]; int m = g(P_MODE); pre_path(p, sizeof p, name); FILE *f = fopen(p, "r"); if (!f) return 0; int old = 0; pre_uses = 0;
    while (fgets(l, sizeof l, f)) { int v = -1, b = !strncmp(l, "Second", 6); char *e = strchr(l, '='); if (!e) continue; if (!strncmp(l, "Own ", 4)) old = 1; if (!strncmp(l + (b ? 7 : 0), m == M_HORN ? b ? "instrument=" : "Instrument=" : b ? "engine=" : "Engine=", b ? 7 : 7)) v = atoi(e + 1);
        if (v < 0) continue; if (m == M_HORN) { if (b) v--; if (v >= PW_ALL) pre_uses |= v > PW_ALL + 2 ? 32 : v > PW_ALL + 1 ? 16 : v > PW_ALL ? 8 : 2; else if (v >= 0) pre_uses |= v >= PW_SYNTH ? 5 : 4; } else pre_uses |= v >= E_WASH ? 32 : v == E_FILT ? 16 : v >= E_INST ? 4 : v == E_GRAINS ? 2 : 1; }       /* first, which engines it is for */
    rewind(f); if (m != M_MIC) lfo_usual(); for (int i = 0; i < P_N; i++) if (of_area(i, m)) atomic_store(&val[i], par[i].def), atomic_store(&mv_by[i], 0); while (fgets(l, sizeof l, f)) take_line(l, m); fclose(f);
    if (old && m == M_HORN && own_at(0) >= 0) for (int i = 0; i < 5; i++) atomic_store(&own[own_at(0)][i], g(P_H1 + i));        /* as 0.9 wrote them */
    pre_changed(); snprintf(pre_now[m], sizeof *pre_now, "%.39s", name); return 1;
}
static void pre_back(void) { int m = g(P_MODE); pre_uses = 63; for (int q = 0; q < PX_KINDS; q++) for (int i = 0; i < 5; i++) atomic_store(&own[q][i], pre_own[q][i]); for (int q = 0; q < LFOS; q++) { atomic_store(&lfo[q].to, pre_lto[q]); for (int i = 0; i < 5; i++) atomic_store(&lfo[q].f[i], pre_lfo[q][i]); } for (int i = 0; i < P_N; i++) if (of_area(i, m)) atomic_store(&val[i], pre_was[i]), atomic_store(&mv_by[i], pre_wb[i]), atomic_store(&mv_far[i], pre_wf[i]); pre_changed(); }
static void pre_name(int new_)         /* the keyboard, with a name to start from that nobody has yet */
{
    int m = g(P_MODE); char a[40], b[40]; pre_new = new_; pre_naming = 1; if (!new_) snprintf(b, sizeof b, "%s", pre[pre_at[m] - PRE_TOP]); else { const char *w = m == M_HORN ? pw_name(g(P_MODEL)) : m == M_MIC ? "TAKEN APART" : g(P_SOUND) > 0 ? sounds[(int)g(P_SOUND)].name : ename(g(P_ENGINE)); np_fit(a, sizeof a, w, 20); for (int n = 1; n < 1000; n++) { char p[100]; snprintf(b, sizeof b, "%s-%d", a, n); pre_path(p, sizeof p, b); if (access(p, F_OK)) break; } }
    NpOpen o = {.title = new_ ? "SAVE PRESET" : "RENAME PRESET", .name = b}; np_open(&o);
}
static void pre_named(int k)
{
    static const int8_t to[BI_COUNT] = {[BI_UP] = NP_UP + 1, [BI_DOWN] = NP_DOWN + 1, [BI_LEFT] = NP_LEFT + 1, [BI_RIGHT] = NP_RIGHT + 1, [BI_A] = NP_A + 1, [BI_B] = NP_B + 1, [BI_X] = NP_X + 1, [BI_Y] = NP_Y + 1, [BI_L1] = NP_L1 + 1, [BI_R1] = NP_R1 + 1, [BI_START] = NP_START + 1, [BI_SELECT] = NP_SELECT + 1};
    int m = g(P_MODE), q = to[k] ? np_button(to[k] - 1) : NP_OPEN; char n[40], p[100], o[100], t[96]; if (q == NP_OPEN) return; pre_naming = 0; if (q != NP_SAVED) return; np_result(n, sizeof n, NULL, NULL, 0); if (!n[0]) { say("It needs a name"); return; } pre_path(p, sizeof p, n);
    if (!access(p, F_OK)) { if (!pre_new && !strcmp(n, pre[pre_at[m] - PRE_TOP])) return; say("That name is taken"); return; }
    if (pre_new) { snprintf(t, sizeof t, pre_write(n) ? "Saved as %s" : "Couldn't save %s", n); say(t); } else { pre_path(o, sizeof o, pre[pre_at[m] - PRE_TOP]); if (rename(o, p)) say("Couldn't rename it"); else { if (!strcmp(pre_now[m], pre[pre_at[m] - PRE_TOP])) snprintf(pre_now[m], sizeof *pre_now, "%s", n); say("Renamed"); } }
    pre_scan(); for (int i = 0; i < npre; i++) if (!strcmp(pre[i], n)) pre_at[m] = i + PRE_TOP;
}
static void pre_press(int k)
{
    if (pre_naming) { pre_named(k); return; } int m = g(P_MODE), *at = &pre_at[m], n = npre + PRE_TOP, on = *at >= PRE_TOP; char p[100], t[96]; const char *nm = on ? pre[*at - PRE_TOP] : ""; int sure = pre_sure; pre_sure = 0;
    if (k == BI_B || k == BI_SELECT) { pre_open = 0; return; }
    if (k == BI_UP) *at = (*at + n - 1) % n; if (k == BI_DOWN) *at = (*at + 1) % n; if (k == BI_L2) *at = *at > 8 ? *at - 8 : 0; if (k == BI_R2) *at = *at + 8 < n ? *at + 8 : n - 1;
    if (k == BI_A) { if (!*at) pre_name(1); else if (*at == 1) pre_back(), say("As it was when you opened this list"); else { snprintf(t, sizeof t, pre_read(nm) ? "%s" : "Couldn't read %s", nm); say(t); } }
    if (!on) return;
    if (k == BI_Y) pre_name(0);
    if (k == BI_X) { if (sure != BI_X + 1) pre_sure = BI_X + 1; else { snprintf(t, sizeof t, pre_write(nm) ? "Saved over %s" : "Couldn't save %s", nm); say(t); } }
    if (k == BI_L1) { if (sure != BI_L1 + 1) pre_sure = BI_L1 + 1; else { pre_path(p, sizeof p, nm); say(unlink(p) ? "Couldn't delete it" : "Deleted"); pre_scan(); if (*at >= npre + PRE_TOP) *at = npre + PRE_TOP - 1; } }
}
static int moved;        /* somewhere else than when it was last saved */
static void cal_start(void) { if (g(P_MODE) == M_HORN) return; cal = CAL_QUIET; cal_t = SDL_GetTicks(); atomic_store(&val[P_LOW], 0); atomic_store(&val[P_HIGH], 0); dirty = 1; dirty_t = cal_t; say("Be quiet for a moment: the room is measured"); }
static void cal_tick(void)             /* once a frame */
{
    static float noise, loud, last, lo, hi; static int same; if (cal == CAL_OFF || cal == CAL_DONE) return; Uint32 t = SDL_GetTicks() - cal_t; if (g(P_MODE) == M_HORN) { cal = CAL_OFF; return; } if (t < 800) { noise = cal == CAL_QUIET ? 0 : noise; if (cal == CAL_LOUD) loud = 0; if (cal == CAL_NOTES) lo = hi = last = 0, same = 0; return; }
    float now = atomic_load(&m_in) / powf(10, g(P_TRIM) / 20); if (cal == CAL_QUIET && now > noise) noise = now; if (cal == CAL_LOUD && now > loud) loud = now;        /* as it comes in, before the trim */
    if (cal == CAL_NOTES) { float h = atomic_load(&h_hz[0]); if (h > 20) h = 69 + 12 * log2f(h / 440); else h = 0; same = h > 0 && fabsf(h - last) < .4f ? same + 1 : 0; last = h; if (same >= (calm ? 5 : 10)) { if (!lo || h < lo) lo = h; if (h > hi) hi = h; } }       /* held for a fifth of a second: not a slip */
    static const int len[] = {0, 4000, 5000, 9000}; if (t < (Uint32)len[cal]) return; char b[96];
    if (cal == CAL_QUIET) say("Now play as loud as you will");
    else if (cal == CAL_LOUD) {
        if (loud < 4 * noise || loud < .002f) { cal = CAL_OFF; say("Hardly heard above the room: more gain on the interface?"); return; }
        float db = roundf(20 * log10f(.5f / loud)); db = db < par[P_TRIM].lo ? par[P_TRIM].lo : db > par[P_TRIM].hi ? par[P_TRIM].hi : db; set(P_TRIM, db); float need = noise / 3 * powf(10, db / 20) * 2.5f - .001f; set(P_GATE, need > 0 ? sqrtf(need * 10) < .1f ? .1f : ceilf(sqrtf(need * 10) * 50) / 50 : .1f); say("Now your lowest note, then your highest, one second each"); }
    else { if (lo > 0) { set(P_LOW, floorf(lo) - 1); set(P_HIGH, ceilf(hi) + 1); char x[20], y[20]; nname(440 * powf(2, (roundf(lo) - 69) / 12), x); nname(440 * powf(2, (roundf(hi) - 69) / 12), y); *strchr(x, ' ') = *strchr(y, ' ') = 0; snprintf(b, sizeof b, "Done: trim %+d dB, gate %d%%, %s to %s", (int)g(P_TRIM), (int)lrintf(g(P_GATE) * 100), x, y); say(b); } else say("Done. No steady note was heard, so any note is let in"); }
    cal++; cal_t = SDL_GetTicks();
}
static float usual(int k) { int m = own_of; return k == P_MODE ? M_FX : m >= 0 && k >= P_H1 && k <= P_H4 ? px_kind[m].set[k - P_H1].at : m >= 0 && k == P_HTAIL ? px_kind[m].tail : par[k].def; }
/* F1, F2: a phrase, recorded, played round, and live again; or the one chosen under SETUP */
static void phrase(void)
{
    int m = g(P_MODE); if (m == M_HORN) { say("A phrase is recorded from the mic: R1"); return; } int s = atomic_load(&tape.state);
    if (!tiles[m] && !heads[m] && here()->row[curs[m][page[m]]] == P_SAVED && g(P_SAVED) > 0 && s == TP_LIVE) { phr_want = g(P_SAVED); return; }
    if (!by_partials() || s != TP_LIVE) { tp_next(&tape); say(s == TP_LIVE ? "Recording a phrase: F1 again to play it round" : s == TP_RECORD ? "Playing it round: change anything. F1 goes back to live" : "Live"); return; }
    s = atomic_load(&phrase_is); atomic_fetch_add(&phrase_go, 1); say(s == PR_LIVE ? "Recording a phrase: F1 again to play it round" : s == PR_RECORD ? "The phrase, round and round: F1 for live again" : "Live");
}
static void quiet(void) { tp_stop(&tape); pthread_mutex_lock(&txm); if (g(P_OUT) > .5f) { pe_off(&mpe, tx, 0); for (int c = 0; c < 16; c++) { uint8_t m[3] = {0xb0 | c, 123, 0}; tx(0, m, 3); } } pthread_mutex_unlock(&txm); for (int i = 0; i < PY_VOICES; i++) atomic_store(&play_hz[i], 0); atomic_store(&play_clear, 1); atomic_store(&panic_, 3); atomic_store(&frozen, 0); say("Silence"); }
/* the engines as they are gone through: by what they do, not by their numbers, which the files have. For the wind controller's second one the numbers are others */
static int e_list(int k, int16_t *to, int8_t *group)
{
    static const uint8_t mine[] = {E_RESYN, E_VOC, E_GRAINS, E_OCT, E_FILT}; int n = 0; const int horn = k == P_MODEL || k == P_MODEL2, first = k == P_ENGINE || k == P_MODEL, of = k == P_MODEL ? 0 : 1;
#define ADD(v, w) (to[n] = (v), group[n++] = (w))
    if (!first) ADD(0, 4); if (!horn) for (int i = 0; i < 5; i++) ADD(mine[i], 0); else if (k == P_MODEL2) for (int i = 1; i <= 3; i++) ADD(PW_ALL + i, 0); if (k != P_MODEL) for (int i = 0; i < WA_KINDS; i++) ADD(horn ? PW_ALL + 4 + i : E_WASH + i, 1);
    if (horn) ADD(PW_SYNTH + of, 2), ADD(PW_SOLO + of, 2); else ADD(E_POLY, 2), ADD(E_MONO, 2);
    for (int i = 0; i < PX_KINDS; i++) ADD((horn ? of : E_INST) + PW_MODELS + (i + 5) % PX_KINDS, 2); for (int i = 0; i < PW_MODELS; i++) ADD((horn ? of : E_INST) + i, 3);      /* the Organelle's eight, then the other five */
#undef ADD
    return n;
}
static int e_at(int k, int16_t *to, int8_t *group, int *n) { *n = e_list(k, to, group); int v = g(k), i = 0; while (i < *n - 1 && to[i] != v) i++; return i; }
static void e_step(int k, int dir, int far_)       /* far_: to the next group */
{
    int16_t to[48]; int8_t group[48]; int n, i = e_at(k, to, group, &n), was = group[i]; do i = (i + dir + n) % n; while (far_ && group[i] == was); if (far_ && dir < 0) while (i > 0 && group[i - 1] == group[i]) i--; set(k, to[i]);
}
/* a setting up or down: a step, a fine one with L2, a big one with R2 or held for long */
static void change(int k, const PnAction *a)
{
    if (k == P_PORT) { if (!a->repeat) next_port(a->dir); return; } int far_ = a->speed == PN_COARSE || a->mods & PN_BIT(PN_R2), choice = par[k].step >= 1 && par[k].hi - par[k].lo < 24.5f; if (choice && a->repeat && a->repeat % 3) return;        /* what is chosen by name goes by no faster than it can be read */
    if (k == P_ENGINE || k == P_ENGINE2 || k == P_MODEL || k == P_MODEL2) { e_step(k, a->dir, far_); return; }       /* they go round */
    if (k == P_ROUTE && !a->repeat) { if (a->dir > 0 && g(k) >= par[k].hi) { set(k, par[k].lo); return; } if (a->dir < 0 && g(k) <= par[k].lo) { set(k, par[k].hi); return; } }       /* round the ends of the lists */
    set(k, g(k) + a->dir * (a->speed == PN_FINE ? fine(k) : par[k].step * (!far_ ? 1 : par[k].step < 1 ? 5 : k == P_TSEMI || k == P_OS1 || k == P_OS2 ? 12 : choice ? 1 : 4)));
}
/* the buttons, as in every brickio app (its docs/controls.md): the arrows move, A selects, X and B change, L2 is for fine steps. SELECT goes back */
static void act(const PnAction *a)
{
    int m = g(P_MODE), *c = &curs[m][page[m]], n = rows(here()), cur = here()->row[*c], id[PAGES], np = 0, at = 0; for (int i = 0; i < PAGES; i++) if (has(m, i)) { if (i == page[m]) at = np; id[np++] = i; } if (!tiles[m] && !has(m, page[m])) page[m] = id[0], tiles[m] = 1, heads[m] = 0;
    if (a->kind == PN_BUTTON && a->button == PN_START) { quiet(); return; }
    if (a->kind == PN_BUTTON && a->button == PN_R1) { pop = 0; if (m) last_mic = m; atomic_store(&val[P_MODE], m ? M_HORN : last_mic); dirty = 1; dirty_t = SDL_GetTicks(); return; }
    if (tiles[m]) {
        if (a->kind == PN_MOVE) { int q = at + a->dx + a->dy * TILES; if (a->dy && (q < 0 || q >= np)) q = a->dy > 0 && at / TILES < (np - 1) / TILES ? np - 1 : at; page[m] = id[q < 0 ? 0 : q >= np ? np - 1 : q]; moved = 1; }
        if (a->kind == PN_PRESS) tiles[m] = 0, moved = 1; return; }
    if (heads[m]) {      /* on the pages' names: a page a press, and round the ends, but not when held */
        if (a->kind == PN_MOVE && a->dx) { const int q = at + a->dx; if ((q >= 0 && q < np) || !a->repeat) page[m] = id[(q + np) % np], moved = 1; }
        else if (a->kind == PN_PRESS || (a->kind == PN_MOVE && a->dy > 0)) heads[m] = 0;
        return; }
    if (a->kind == PN_DICE) { if (a->repeat) return; if (!(a->mods & PN_BIT(PN_L2))) return;       /* Y: no dice here, and by itself nothing, so that a slip does no harm. With L2: the usual */
        if (pop && pop_at == 1) atomic_store(&mv_by[cur], 0); else if (pop && pop_at == 2) atomic_store(&mv_far[cur], 0); else set(cur, usual(cur)), say("As usual"); dirty = 1; dirty_t = SDL_GetTicks(); return; }
    if (pop) { int mv = moves(cur), ln = mv ? 3 : 1, by = atomic_load(&mv_by[cur]);
        if (a->kind == PN_PRESS) { pop = 0; return; } if (a->kind == PN_MOVE && a->dy) { pop_at = (pop_at + a->dy + ln) % ln; return; } if (a->kind == PN_MOVE) { *c = (*c + a->dx + n) % n; pop_at = 0; return; } if (a->kind != PN_CHANGE) return;
        if (pop_at == 1) { if (a->repeat % 3) return; atomic_store(&mv_by[cur], (by + a->dir + MV_N) % MV_N); if (!by && atomic_load(&mv_far[cur]) == 0) atomic_store(&mv_far[cur], .5f); } else if (pop_at == 2) { float x = atomic_load(&mv_far[cur]) + a->dir * (a->speed == PN_FINE ? .01f : a->speed == PN_COARSE || a->mods & PN_BIT(PN_R2) ? .1f : .02f); atomic_store(&mv_far[cur], x < -1 ? -1 : x > 1 ? 1 : x); } else change(cur, a);
        dirty = 1; dirty_t = SDL_GetTicks(); if ((int)g(P_MODE) != m) pop = 0; return; }
    if (a->kind == PN_MOVE && a->dy < 0 && *c < CELLS) { heads[m] = 1; return; }       /* up from the first row: the pages' names */
    if (a->kind == PN_MOVE) { moved = 1; if (a->dy) { int q = *c + CELLS * a->dy; *c = q < 0 ? *c : q < n ? q : *c / CELLS < (n - 1) / CELLS ? n - 1 : *c; }
        else { int q = *c + a->dx; if (q >= 0 && q < n && q / CELLS == *c / CELLS) *c = q; else if (!a->repeat) { int row = *c / CELLS; page[m] = id[(at + a->dx + np) % np]; n = rows(here()); q = a->dx > 0 ? CELLS * row : CELLS * row + CELLS - 1; curs[m][page[m]] = q < n ? q : a->dx > 0 ? 0 : n - 1; } } }       /* past the side: the next page */
    if (a->kind == PN_CHANGE) change(cur, a);
    if (a->kind == PN_PRESS) { if (cur == P_CAL) cal_start(); else if (cur == P_SAVED && g(P_SAVED) > 0) phrase(); else pop = 1, pop_at = 0; }
}
static void draw_presets(void)
{
    static const char *const what[3] = {"WIND CONTROLLER", "TAKEN APART", "SYNTHESIS"}; if (pre_naming) { np_draw(looks(), 0, 0, W, H); return; } int m = g(P_MODE), at = pre_at[m], n = npre + PRE_TOP, fit = 10, top = at - fit / 2; char t[96]; if (top > n - fit) top = n - fit; if (top < 0) top = 0;
    const int x = 40, y = 40, w = 560, h = 400; gfx_fill(x - 3, y - 3, w + 6, h + 6, ACC); gfx_fill(x, y, w, h, BG); gfx_text(x + 16, y + 10, "PRESETS", ACC, FONT_LARGE); txt(x + 170, y + 17, what[m], DIM);
    for (int i = 0; i < fit && top + i < n; i++) { int k = top + i, q = y + 48 + 28 * i, on = k == at; gfx_fill(x + 8, q, w - 16, 26, on ? 0x2c4047 : PAN); if (on) gfx_fill(x + 8, q, 4, 26, ACC); int cur = k >= PRE_TOP && !strcmp(pre[k - PRE_TOP], pre_now[m]); txt(x + 22, q + 5, k == 0 ? "+ save what you hear now" : k == 1 ? "- as it was before this list" : pre[k - PRE_TOP], k < PRE_TOP ? DIM : cur ? ACC : INK); if (cur) txt(x + w - 110, q + 5, "last used", DIM); }
    if (n > fit) gfx_fill(x + w - 6, y + 48 + 280 * top / n, 4, 280 * fit / n, 0x506065);
    const char *said = note[0] && SDL_GetTicks() - note_t < 2500 ? note : NULL; if (pre_sure) snprintf(t, sizeof t, pre_sure == BI_X + 1 ? "X again: save over %s" : "L1 again: delete %s", at >= PRE_TOP ? pre[at - PRE_TOP] : ""); else if (said) snprintf(t, sizeof t, "%s", said); else strcpy(t, npre ? "" : "None yet. A on the first line keeps this sound."); txt(x + 16, y + 338, t, pre_sure ? HOT : ACC);
    txt(x + 16, y + 370, at < PRE_TOP ? "A choose   B close" : "A load  X save over  Y rename  L1 delete  B close", DIM);
}
/* the templates for the Korg nanoKONTROL Studio and nanoKEY Studio, with the controller numbers they come with. The first has five scenes, on
 * channels 11 to 15 in controllers/Pneuma.nktrl_st_set (anything else is the first scene): knobs, then sliders */
enum { NM_PERFORM, NM_GRAINS, NM_SYNTH, NM_RESYNTH, NM_WIND, NM_APART, NM_FILTER, NM_ENV, NM_ROUTING, NM_VCF, NM_DRIVE, NM_SUSTAIN, NM_STRINGS, NM_SMEAR, NM_DRONE, NM_SHRED, NM_FLEX, NM_N };
static const int16_t nano_map[NM_N][16] = {
    [NM_PERFORM] = {P_YCUT, P_YRES, P_TSIZE, P_TDENS, P_TSEMI, P_XDEPTH, P_RFORM, P_RBLUR, P_OWN, P_RESYN, P_SYNTH, P_VOC, P_TEX, P_YGLIDE, P_YREL, P_BALANCE},
    [NM_GRAINS] = {P_TSIZE, P_TDENS, P_TFADE, P_TWIDE, P_TREACH, P_TSEMI, P_TOCT, P_TSCAT, P_OWN, P_TEX, P_TSUB1, P_TSUB2, P_TSUB3, P_XDEPTH, P_XTONE, P_XPLAIN},
    [NM_SYNTH] = {P_MORPH, P_FM, P_RATIO, P_FEEDBACK, P_YSHAPE, P_FOLD, P_SYM, P_YMIX2, P_YCUT, P_YRES, P_YLOUD, P_YBRIGHT, P_GATED, P_YDRIVE, P_YATT, P_YREL},
    [NM_RESYNTH] = {P_RPITCH, P_RFORM, P_RHARM, P_RSPREAD, P_RBLUR, P_RDETAIL, P_RBREATH, P_RPULL, P_OWN, P_RESYN, P_RSUB, P_RSUB2, P_RSUB3, P_VOC, P_RSPEED, P_YGLIDE},
    [NM_WIND] = {P_H1, P_H2, P_H3, P_H4, P_HTAIL, P_HRUB, P_VIB, P_SPACE, P_LEVEL, P_BRIGHT, P_AIRN, P_GROWL, P_HGLIDE, P_LEVEL2, P_XDEPTH, P_XPLAIN},
    [NM_APART] = {P_BODY, P_SPLIT, P_SOURCE, P_KIND, P_DRONE, P_HALL, P_GATE, P_DRY, P_BODY, P_SPLIT, P_SOURCE, P_HALL, P_DRY, END, END, END},
    [NM_FILTER] = {P_YDRIVE, P_YCUT, P_YRES, P_YLOUD, P_YBRIGHT, P_GATED, P_YATT, P_YREL, END, END, END, END, END, END, END, END},
    [NM_VCF] = {P_KCUT, P_KRES, P_KDRIVE, P_KFOL, P_KFUP, P_KFDOWN, P_KENV, P_KDEC, END, END, END, END, END, END, END, END},
    [NM_DRIVE] = {P_KDRIVE, P_VTONE, P_VLEVEL, P_KCUT, P_KRES, P_KFOL, P_KENV, P_FILT, END, END, END, END, END, END, END, END},
    [NM_SUSTAIN] = {P_ULEN, P_UBLOOM, P_UDARK, P_UOCT, P_UWIDE, P_WSUS, P_BALANCE, P_OWN, END, END, END, END, END, END, END, END},
    [NM_STRINGS] = {P_GLEN, P_GDARK, P_GBUZZ, P_GTUNE, P_GLOW, P_GWIDE, P_WSTR, P_OWN, END, END, END, END, END, END, END, END},
    [NM_SMEAR] = {P_MSLOW, P_MBLUR, P_MLEN, P_MDARK, P_MWIDE, P_WSME, P_BALANCE, P_OWN, END, END, END, END, END, END, END, END},
    [NM_DRONE] = {P_NCATCH, P_NFADE, P_NDARK, P_NOCT, P_NSWAY, P_NWIDE, P_WDRO, P_OWN, END, END, END, END, END, END, END, END},
    [NM_FLEX] = {P_ZTIME, P_ZPITCH, P_ZFORM, P_ZBEATS, P_ZKIND, P_WSME, P_BALANCE, P_OWN, END, END, END, END, END, END, END, END},
    [NM_SHRED] = {P_CSTEP, P_CMUCH, P_CBACK, P_CAGAIN, P_CJUMP, P_CGATE, P_WCUT, P_OWN, END, END, END, END, END, END, END, END},
    [NM_ENV] = {P_FENV, P_EATT, P_FDECAY, P_ESUS, P_EREL, P_FOPEN, P_FUP, P_FDOWN, END, END, END, END, END, END, END, END},
    [NM_ROUTING] = {P_ROUTE, P_BALANCE, P_XDEPTH, P_XTONE, P_XPLAIN, P_OWN, P_LEVEL, P_LEVEL2, END, END, END, END, END, END, END, END}};
/* the nanoKEY's eight knobs go with the page that is open; from the icons, and the pages with none of their own, they are the first scene's */
static int nano_page(int m, int map) { static const struct { const char *n; int map; } of[] = {{"GRAINS", NM_GRAINS}, {"OSC", NM_SYNTH}, {"FILTER", NM_FILTER}, {"ENV", NM_ENV}, {"RESYNTH", NM_RESYNTH}, {"ROUTING", NM_ROUTING}, {"VCF", NM_VCF}, {"DRIVE", NM_DRIVE}, {"SUSTAIN", NM_SUSTAIN}, {"STRINGS", NM_STRINGS}, {"SMEAR", NM_SMEAR}, {"DRONE", NM_DRONE}, {"SHRED", NM_SHRED}, {"FLEX", NM_FLEX}}; const char *n = pages[m][page[m]].name; if (!tiles[m] && !n[1]) return NM_WIND; for (int i = 0; i < (int)(sizeof of / sizeof *of) && !tiles[m]; i++) if (!strcmp(n, of[i].n)) return of[i].map; return m == M_FX ? NM_PERFORM : map; }
/* a knob or slider takes a setting up only where the setting is: nothing jumps when it was changed elsewhere meanwhile */
static void nano_turn(int id, int k, int v)
{
    static struct { int k, at; float set; } was[40]; static int first = 1; if (first) { for (int i = 0; i < 40; i++) was[i].k = -1; first = 0; } if (k == END) return; if (k >= P_H1 && k <= P_HTAIL) { const char *n = pages[area()][page[area()]].name; own_take(own_at(!tiles[area()] && !strcmp(n, "B") ? 1 : own_at(0) < 0)); if (own_of < 0 || (k <= P_H4 && !px_kind[own_of].set[k - P_H1].name)) return; }       /* those of the page that is open, or of engine A */
    float lo = par[k].lo, span = par[k].hi - lo, t = v <= 64 ? v / 128.f : .5f + (v - 64) / 126.f, x = lo + span * t, now = (g(k) - lo) / span; if (par[k].step >= 1) x = roundf(x); char a[40], b[96];
    int has_ = was[id].k == k && fabsf(g(k) - was[id].set) < 1e-4f; if (!has_) { float p = was[id].k == k ? was[id].at / 127.f : t, c = t < p ? t : p, d = t < p ? p : t, near_ = par[k].step >= 1 && .51f / span > .03f ? .51f / span : .03f; has_ = now >= c - near_ && now <= d + near_; }
    was[id].k = k; was[id].at = v; if (has_) { set(k, x); was[id].set = g(k); } else was[id].set = 1e9f; shown(k, a); snprintf(b, sizeof b, has_ ? "%s: %s" : t < now ? "%s is at %s: turn up to take it" : "%s is at %s: turn down to take it", title(k), a); say(b);
}
static void nano_set(int k, int v) { char a[40], b[90]; set(k, par[k].lo + (par[k].hi - par[k].lo) * v / 127); shown(k, a); snprintf(b, sizeof b, "%s: %s", title(k), a); say(b); }        /* a pad is touched anywhere: straight there */
static void nano_go(int d) { PnAction a = {.kind = PN_MOVE, .dx = d}; pop = 0; act(&a); }
static void nano_sound(int d) { int k = (int)g(P_MODE) == M_HORN ? P_MODEL : P_SOUND; char a[40]; if ((int)g(P_MODE) == M_MIC) return; if (k == P_MODEL) e_step(k, d, 0); else set(k, g(k) + d); shown(k, a); say(a); }
static void nano_engine(int k, int e) { char a[40], b[60]; if ((int)g(P_MODE) != M_FX) return; set(k, e); shown(k, a); snprintf(b, sizeof b, "%s: %s", title(k), a); say(b); }
static void nanos(void)                /* once a frame */
{
    while (nano_r != atomic_load(&nano_w)) { const uint8_t *q = nanoq[nano_r++ & 255]; int from = q[0], c = q[1], v = q[2], m = g(P_MODE), map = m == M_HORN ? (from & 15) == NM_GRAINS && runs(P_TEX) && !(from & 0x40) ? NM_GRAINS : runs(P_SYNTH) && ((from & 15) == NM_SYNTH || own_at(0) < 0) ? NM_SYNTH : NM_WIND : m == M_MIC ? NM_APART : from < NM_WIND ? from : NM_PERFORM;
        if (from & 0x40) { static const uint8_t pads[8] = {43, 48, 50, 49, 36, 38, 42, 46};
            if (from & 0x20) { for (int i = 0; i < 8; i++) if (pads[i] == c) { if (i == 6) atomic_store(&frozen, v > 0 && m != M_HORN); else if (v && i < 5) nano_engine(P_ENGINE, i + 1); else if (v && i == 5) phrase(); else if (v) quiet(); } }
            else if (c == 1 || c == 16) nano_set(m == M_FX ? P_XDEPTH : m == M_MIC ? P_SPLIT : P_H1, v); else if (c == 17) nano_set(m == M_FX ? P_YCUT : m == M_MIC ? P_BODY : P_H2, v); else if (c == 18) ;       /* the pad: across, up; and whether it is touched */
            else nano_turn(c - 20, nano_map[m == M_MIC ? NM_APART : nano_page(m, map)][c - 20], v); continue; }
        static const uint8_t slider[8] = {2, 3, 4, 5, 6, 8, 9, 12}, solo[8] = {29, 30, 31, 33, 34, 35, 36, 37}; int hit = 0;
        if (c >= 13 && c <= 20) { nano_turn(8 + c - 13, nano_map[map][c - 13], v); continue; } for (int i = 0; i < 8 && !hit; i++) if (slider[i] == c) nano_turn(16 + i, nano_map[map][8 + i], v), hit = 1;
        if (hit) continue; if (c == 54) { static int on; if (v) { on = !atomic_load(&frozen); atomic_store(&frozen, on && m != M_HORN); say(on ? "Frozen" : "Live"); } continue; } if (!v) continue;        /* the buttons, as they go down */
        for (int i = 0, n = 0; i < PAGES; i++) if (has(m, i) && n++ < 8 && solo[n - 1] == c) page[m] = i, tiles[m] = heads[m] = 0, pop = 0, moved = 1;
        if (c >= 21 && c <= 25) nano_engine(P_ENGINE, c - 20); else if (c >= 46 && c <= 50) nano_engine(P_ENGINE2, c - 45); else if (c == 51) nano_engine(P_ENGINE2, 0);
        else if (c >= 38 && c <= 45 && m == M_FX) { set(P_ROUTE, c - 38); say(fx_routes[c - 38]); }
        else if (c == 80 || c == 81) phrase(); else if (c == 63) quiet(); else if (c == 60 || c == 61) nano_go(c == 60 ? -1 : 1); else if (c == 56 || c == 57) nano_sound(c == 56 ? -1 : 1); else if (c == 55) pre_open ? (void)(pre_open = 0) : pre_show(); }
}
/* a button, from the pad or a test: the audio pop-up has them all while it is open, then the presets, then the update's box, then the page */
static PadNav nav;
static int other(int k, int again)
{
    static const int8_t to[BI_COUNT] = {[BI_UP] = UAP_UP + 1, [BI_DOWN] = UAP_DOWN + 1, [BI_LEFT] = UAP_LEFT + 1, [BI_RIGHT] = UAP_RIGHT + 1, [BI_A] = UAP_A + 1, [BI_B] = UAP_B + 1, [BI_X] = UAP_X + 1, [BI_Y] = UAP_Y + 1, [BI_L1] = UAP_L1 + 1, [BI_R1] = UAP_R1 + 1};
    if (uap_is_open()) { if (to[k] && (!again || k == BI_UP || k == BI_DOWN)) uap_button(to[k] - 1), uap_new = 1; return 1; }        /* (held, it doesn't run through the interfaces) */
    if (pre_open) { if (!again || k == BI_UP || k == BI_DOWN || k == BI_LEFT || k == BI_RIGHT || k == BI_L2 || k == BI_R2) pre_press(k), uap_new = 1; return 1; }
    return 0;
}
static void button(int k, int down)
{
    static const int8_t to[BI_COUNT] = {[BI_UP] = PN_UP + 1, [BI_DOWN] = PN_DOWN + 1, [BI_LEFT] = PN_LEFT + 1, [BI_RIGHT] = PN_RIGHT + 1, [BI_A] = PN_A + 1, [BI_B] = PN_B + 1, [BI_X] = PN_X + 1, [BI_Y] = PN_Y + 1, [BI_L1] = PN_L1 + 1, [BI_R1] = PN_R1 + 1, [BI_L2] = PN_L2 + 1, [BI_R2] = PN_R2 + 1, [BI_START] = PN_START + 1};
    PnAction a; if (down && (uap_is_open() || pre_open)) { pn_release_all(&nav); other(k, 0); return; } if (down && upd_key(k)) return;
    if (k == BI_F1 || k == BI_F2) { if (down) phrase(); return; } if (to[k] && pn_button(&nav, to[k] - 1, down, SDL_GetTicks(), &a)) act(&a);
}
/* SELECT: a tap goes back, from the details to the page to the icons (and from them to the page again); held it opens the presets */
static void sel(int down) { if (down) { if (!other(BI_SELECT, 0)) sel_at = SDL_GetTicks() | 1; } else if (sel_at) { int m = g(P_MODE); sel_at = 0; if (pop) pop = 0; else tiles[m] = !tiles[m], heads[m] = 0, moved = 1; } }
static void sel_tick(void) { if (sel_at && SDL_GetTicks() - sel_at >= SEL_HOLD) sel_at = 0, pre_show(); }
/* what is playing, and how loud it comes and goes: a line at each change and every ten seconds, so that a log tells what was heard */
static int fake_usb;             /* tests: 1 there, 2 gone */
static void told(const UaStatus *u)
{
    static float in_, out_; static Uint32 at, mute; static int was[5] = {-1}, mute_said; static char t[96]; Uint32 n = SDL_GetTicks(); int m = g(P_MODE), now[5] = {m, m ? 0 : (int)g(P_MODEL), (int)g(P_ENGINE), (int)g(P_ENGINE2), atomic_load(&tape.state)}, turned = memcmp(was, now, sizeof now) != 0; float a = atomic_load(&m_in), b = atomic_load(&m_out); if (a > in_) in_ = a; if (b > out_) out_ = b;
    int q = usb_watch(u->key_out, u->out_name, u->out_auto); if (q >= 2) usb_where(); if (q == 1 || q == 2) { snprintf(t, sizeof t, q == 1 ? "%s has left USB" : "%s is back", usb_name); say(t); perf_log("USB", "%s, %s", t, q == 1 ? "as if unplugged. The kernel's last words on it:" : "the kernel:"); kernel_says(); all = 1; }
    if (turned || n - at > 10000) { static const char *const tp[] = {"live", "recording a phrase", "a phrase going round"}; perf_log("PLAY", "%s: %s%s%s, %s | in %.0f dB, out %.0f dB%s", modes[m], m == M_HORN ? pw_name(g(P_MODEL)) : m == M_FX ? ename(now[2]) : "-", m == M_FX && now[3] ? " + " : "", m == M_FX && now[3] ? ename(now[3]) : "", tp[now[4]], 20 * log10f(in_ + 1e-6f), 20 * log10f(out_ + 1e-6f), turned ? " (until this change)" : ""); at = n; in_ = out_ = 0; memcpy(was, now, sizeof was); }
    if (m == M_FX && a > .03f && b < .001f) { if (!mute) mute = n | 1; else if (n - mute > 1500 && !mute_said) mute_said = 1, perf_log("ISSUE", "sound is coming in and nothing goes out: engines %s %.2f, %s; own %.2f; notes from %d", ename(now[2]), g(layer_at(0)), ename(now[3]), g(P_OWN), (int)g(P_FROM)); } else mute = 0, mute_said = 0;
}
/* MENU: a tap leaves (1), held it opens the audio pop-up */
static int menu(int down) { if (down) { uap_menu_press(SDL_GetTicks()); return 0; } return uap_menu_release(SDL_GetTicks()) == UAP_MENU_QUIT; }
int main(int argc, char **argv)
{
    load(); sem_init(&go, 0, 0); pw_init(&syn[0]); pw_init(&syn[1]); fx_init(&fx); pthread_t th;
    if ((argc == 5 || argc == 6) && !strcmp(argv[1], "--file")) {      /* tests: a mono float file through the same two threads; the last: one of the ready-made sounds */
        if (argc == 6) set(P_SOUND, atoi(argv[5]));
        set(P_MODE, atoi(argv[4])); pthread_create(&th, NULL, worker, NULL); FILE *i = fopen(argv[2], "rb"), *o = fopen(argv[3], "wb"); float m[64], s[128], q[384]; while (fread(m, 4, 64, i) == 64) { for (int k = 0; k < 64; k++) s[2 * k] = s[2 * k + 1] = m[k]; process_mc(s, 2, q, 6, 64, 1, 0); fwrite(q, 4, 384, o); usleep(700); } fclose(o); fprintf(stderr, "late %u\n", atomic_load(&late)); return 0; }
    if (getenv("PN_SOUND")) { FILE *f = fopen(getenv("PN_SOUND"), "rb"); if (f) { fseek(f, 0, SEEK_END); sound_n = ftell(f) / 4; rewind(f); if (sound_n > 0) { float *b = malloc(sound_n * 4); if (fread(b, 4, sound_n, f) == (size_t)sound_n) sound = b; } fclose(f); } }
    ua_pin("PN");        /* before any thread: the audio gets cores of its own, and the interfaces move to the newer driver */
    perf_init("PN", NULL); mlockall(MCL_CURRENT | MCL_FUTURE); SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_JOYSTICK) < 0) { fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 1; }
    SDL_ShowCursor(SDL_DISABLE); win = SDL_CreateWindow("Pneuma", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 1024, 768, SDL_WINDOW_SHOWN | (getenv("PN_WINDOWED") ? 0 : SDL_WINDOW_FULLSCREEN)); if (!win) return 1;
    make_screen(1); gfx_target(fb); bi_init("PN"); bi_open_joysticks(); pthread_create(&th, NULL, worker, NULL); pe_init(&mpe); midi_set_raw(raw, NULL); midi_set_clock(clocked, NULL); midi_start(getenv("PN_MIDI"), NULL);
    UaConfig ac = {.app = "PN", .process = process, .process_mc = process_mc, .log = perf_log, .settings = "audio.txt", .opened = opened}; ua_start(&ac); uap_set_title("Pneuma"); phr_scan(); padnav_init(&nav);
    int held[BI_COUNT] = {0}; Uint32 rep = 0; const char *script = getenv("PN_KEYS"); int fr = 0, shot = 0, again = 0;
    for (int go_on = 1; go_on;) { Uint32 t0 = SDL_GetTicks(); SDL_Event e;
        while (SDL_PollEvent(&e)) { if (e.type == SDL_QUIT) go_on = 0; else if (e.type == SDL_AUDIODEVICEADDED || e.type == SDL_AUDIODEVICEREMOVED) ua_event(&e); else if (e.type == SDL_RENDER_TARGETS_RESET) reset = 1; else if (e.type == SDL_RENDER_DEVICE_RESET) reset = 2; else if (e.type == SDL_JOYDEVICEADDED) bi_open_joysticks();
            BiEvent v[8]; int n = bi_event(&e, v, 8); for (int i = 0; i < n; i++) { if (v[i].type == BI_EV_STICK) { atomic_store(&stick[v[i].stick * 2], v[i].x); atomic_store(&stick[v[i].stick * 2 + 1], v[i].y); continue; } held[v[i].button] = v[i].down; if (v[i].button == BI_L1) atomic_store(&frozen, v[i].down && !uap_is_open() && !pre_open); if (v[i].button == BI_MENU) { if (menu(v[i].down)) go_on = 0; continue; } if (v[i].button == BI_SELECT && !uap_menu_held()) { sel(v[i].down); continue; } if (v[i].down && uap_menu_held()) uap_menu_combo(); button(v[i].button, v[i].down); if (v[i].down) rep = t0 + 350; } }
        uap_menu_tick(SDL_GetTicks()); sel_tick();
        static const int rk[] = {BI_UP, BI_DOWN, BI_LEFT, BI_RIGHT, BI_L2, BI_R2}; if (uap_is_open() || pre_open) { pn_release_all(&nav); if (t0 > rep) for (int i = 0; i < 6; i++) if (held[rk[i]]) other(rk[i], 1), rep = t0 + 50; }
        else { PnAction a[8]; int n = pn_tick(&nav, SDL_GetTicks(), a, 8); for (int i = 0; i < n; i++) act(&a[i]); }
        { MidiEv junk[64]; while (midi_poll(junk, 64) == 64) ; } look_ports(); nanos(); cal_tick();
        int nt = ua_tick(); for (int b = 1; b <= UA_NOTE_LAST; b <<= 1) if (nt & b) { char x[96]; say(ua_note_text(b, x, sizeof x)); perf_log("AUDIO", "%s", x); }
        { static int was, told_; int l = atomic_load(&light); if (l != was && ++told_ < 30) perf_log("AUDIO", l ? "little time left: fewer grains and layers at once (%d)" : "time enough: all grains and layers again", l); was = l; }
        { static Uint32 at; static int slowed, said, off = -1; if (off < 0) off = access("no_keep_awake", F_OK) == 0; if (!off && SDL_GetTicks() - at > 1000) { char was[40]; at = SDL_GetTicks(); const int r = awake_look("", was, sizeof was);
            if (r > 0 && ++slowed <= 20) perf_log("AWAKE", "the processor had been slowed (%s): back at full speed (%d so far)", was, slowed); else if (r < 0 && !said) said = 1, perf_log("AWAKE", "the processor is on %s and can't be put back", was); } }
        phrases(); flexes(); if (upd_tick(SDL_GetTicks(), pop || pre_open || uap_is_open() || atomic_load(&phrase_is) == PR_RECORD || atomic_load(&tape.state) == TP_RECORD)) go_on = 0, again = RELAUNCH_STATUS;
        { static int net = 1; if (net && upd_idle()) net = 0, ua_wifi(0); UaStatus s; ua_status(&s); if (fake_usb) snprintf(s.key_out, sizeof s.key_out, "%s", fake_usb == 1 ? "1" : ""), strcpy(s.out_name, "Test, USB Audio"), s.out_auto = 1; told(&s); atomic_store(&in_pair, s.in_pair); atomic_store(&out_pair, s.out_pair); }       /* nothing more to ask GitHub: the audio mode may turn Wi-Fi off */
        draw(); if (script && *script && ++fr > 20 && fr % 6 == 0) { char c = *script++; if (c == '!') { char p[60]; sprintf(p, "shot%d.ppm", shot++); FILE *f = fopen(p, "wb"); if (!f) continue; fprintf(f, "P6 %d %d 255\n", W, H); for (int i = 0; i < W * H; i++) fputc(fb[i] >> 16, f), fputc(fb[i] >> 8, f), fputc(fb[i], f); fclose(f); } else { const char *ks = "udlrabxyLR[]stm12", *q = strchr(ks, c); if (c == 'U') fake_usb = fake_usb == 1 ? 2 : 1; else if (c == 'm' || c == 'n') { if (menu(c == 'm')) go_on = 0; } else if (c == 's' || c == 'S' || c == 'e') { if (c != 'e') sel(1); if (c != 'S') sel(0); } else if (c == 'f' || c == 'F') button(BI_L2, c == 'f'); else if (q) { button(q - ks, 1); button(q - ks, 0); } } }
        present(); perf_frame((uint64_t)(SDL_GetTicks() - t0) * 1000); perf_tick(); if (dirty && SDL_GetTicks() - dirty_t > 2000) save(); { static Uint32 busy; static unsigned nw; unsigned q = atomic_load(&nano_w); for (int i = 0; i < BI_COUNT; i++) if (held[i]) busy = t0; if (q != nw || !busy || (script && *script) || uap_is_open() || pre_open) busy = t0, nw = q; calm = t0 - busy > 3000; } Uint32 d = SDL_GetTicks() - t0, full = calm ? 40 : 20; if (d < full) SDL_Delay(full - d); }
    if (dirty || moved) save();
    upd_finish();
    if ((int)g(P_OUT) == S_MPE) { pthread_mutex_lock(&txm); pe_off(&mpe, tx, 0); pthread_mutex_unlock(&txm); }
    ua_stop(); atomic_store(&run, 0); sem_post(&go); pthread_join(th, NULL); midi_stop(); bi_switch_close(); perf_close(); SDL_Quit(); return again;
}
