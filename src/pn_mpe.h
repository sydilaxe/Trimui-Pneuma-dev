/* SPDX-License-Identifier: GPL-3.0-or-later */
/* pn_mpe - MPE both ways: which zone a channel is in and how far its bend goes (PnZone), and any controller made into MPE (PnMpe). */
#pragma once
#include <stdint.h>
enum { PZ_AUTO, PZ_ON, PZ_OFF };       /* as the sender says (its MPE Configuration Message); always; never */
typedef struct { uint8_t lo, hi, msb[16], lsb[16]; int16_t range[16]; } PnZone;     /* members of the lower and upper zone; range -1: not told */
void pz_init(PnZone *);
int  pz_cc(PnZone *, int ch, int cc, int v);                    /* 1 if it was set-up (RPN), and so not a control */
int  pz_master(const PnZone *, int how, int ch);                /* the channel that speaks for ch's whole zone; -1: ch is on its own; ch itself if it is one */
float pz_range(const PnZone *, int how, int ch, float plain);   /* semitones for a full bend; plain: for a channel outside MPE */

#define PE_MEMBERS 8                   /* sent as a lower zone: master channel 1, notes on 2 to 9 */
typedef void (*PeSend)(void *user, const uint8_t *m, int n);
typedef struct {
    PnZone z; float bend[16], breath[16], tone[16], key[16][128]; uint8_t seen[16], vel[16];
    struct { int on, ch, note; unsigned age; int bend, press, tone; } m[PE_MEMBERS]; unsigned t;
} PnMpe;
void pe_init(PnMpe *);
void pe_announce(PeSend, void *);      /* the zone and its bend range: at each connection */
void pe_in(PnMpe *, int how, float plain, const uint8_t *m, int n, PeSend, void *);
void pe_off(PnMpe *, PeSend, void *);
