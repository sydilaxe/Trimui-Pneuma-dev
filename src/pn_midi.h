/* pn_midi - what Pneuma hears, as MIDI: notes or chords with their bends, and CCs for level and timbre. */
#ifndef PN_MIDI_H
#define PN_MIDI_H
#include "pn_split.h"
enum { PM_MPE, PM_MONO, PM_CHORD };       /* a channel a note; one channel, one note; one channel, chords, no bends */
typedef void (*PmSend)(void *user, int st, int d1, int d2);   /* d2 -1: a two-byte message */
typedef struct {
    int mode, channel;                    /* channel 0..15 for MONO and CHORD; MPE is the lower zone, 1 + 2..5 */
    float bend_range;                     /* semitones, as the synth has it: 48 for MPE, 2 for most mono synths */
    float bend_max;                       /* a note is started again when it has gone further than this */
    int steps;                            /* 1: a pitch that settles on another semitone is a new note (singing); 0: it is a bend */
    int cc_volume, cc_breath, cc_bright, cc_throat, cc_jaw, cc_tongue, cc_hiss;    /* -1 is off. jaw, tongue: the first two formants */
} PmParams;
#define PM_CCS 7
typedef struct { int on[PN_VOICES], bend[PN_VOICES], press[PN_VOICES], still[PN_VOICES]; float prev[PN_VOICES]; int cc[PM_CCS], num[PM_CCS], shine[PN_VOICES]; float vol; unsigned frame; } Pm;
void pm_values(const Pm *, const PnHeard *, float out[PM_CCS]);         /* 0..1, in the order of PmParams */
void pm_defaults(PmParams *, int mode);
void pm_init(Pm *);
void pm_setup(const PmParams *, PmSend, void *);       /* once per connection: MPE zone and bend range */
void pm_tick(Pm *, const PmParams *, const PnHeard *, PmSend, void *);   /* after each pn_process, and pn_shine for MPE: brightness goes to each note's channel for that note, and to the master channel for the whole */
void pm_off(Pm *, const PmParams *, PmSend, void *);
#endif
