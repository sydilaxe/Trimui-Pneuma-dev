/* SPDX-License-Identifier: GPL-3.0-or-later */
/* pn_mpe - MPE both ways: which zone a channel is in and how far its bend goes (PnZone), and any controller made into MPE (PnMpe). */
#pragma once
#include <stdint.h>
/* as the sender says (its MPE Configuration Message); always; never; a channel for each note from a sender that doesn't say so (Lekholm DM48X):
 * 2-16 are notes, bends are plain ones, CC 7 is breath too, and channel 1 speaks for all of them, unless notes come on it: then it is one more hole */
enum { PZ_AUTO, PZ_ON, PZ_OFF, PZ_EACH };
#define PZ_RECENT 16                   /* notes elsewhere since channel 1's last one, after which it speaks for all (again) */
typedef struct { uint8_t lo, hi, msb[16], lsb[16]; int16_t range[16]; uint8_t one, since; } PnZone;     /* members of the lower and upper zone; range -1: not told; one: the note held on channel 1, + 1; since: notes elsewhere after its last */
void pz_init(PnZone *);
int  pz_cc(PnZone *, int ch, int cc, int v);                    /* 1 if it was set-up (RPN), and so not a control */
int  pz_master(const PnZone *, int how, int ch);                /* the channel that speaks for ch's whole zone; -1: ch is on its own; ch itself if it is one */
int  pz_note(PnZone *, int ch, int note, int on);               /* every note on and off. 1: channel 1 has become the one that speaks for all, -1: it has stopped (PZ_EACH) */
void pz_quiet(PnZone *);               /* all notes off */
int  pz_breath(int how, int cc);       /* 1 if this controller is breath */
int  pz_is_dm48(const char *port);     /* by its name */
float pz_range(const PnZone *, int how, int ch, float plain);   /* semitones for a full bend; plain: for a channel outside MPE */

#define PE_MEMBERS 8                   /* sent as a lower zone: master channel 1, notes on 2 to 9 */
typedef void (*PeSend)(void *user, const uint8_t *m, int n);
typedef struct {
    PnZone z; float bend[16], breath[16], tone[16], key[16][128]; uint8_t seen[16], vel[16];
    struct { int on, ch, note; unsigned age; int bend, press, tone; } m[PE_MEMBERS]; unsigned t;
    float tune[12];                    /* semitones, for C, C#, ... B: goes out in each note's bend */
} PnMpe;
void pe_init(PnMpe *);
void pe_announce(PeSend, void *);      /* the zone and its bend range: at each connection */
void pe_in(PnMpe *, int how, float plain, const uint8_t *m, int n, PeSend, void *);
void pe_off(PnMpe *, PeSend, void *);
