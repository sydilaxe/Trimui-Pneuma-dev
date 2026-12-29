/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "pn_scale.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* the scale families and their modes are Amble Lite's */
static const struct { const char *name, *notes; } sc[PS_SCALES] = {{"all twelve", "0123456789AB"},
    {"major (ionian)", "024579B"}, {"dorian", "023579A"}, {"phrygian", "013578A"}, {"lydian", "024679B"}, {"mixolydian", "024579A"}, {"minor (aeolian)", "023578A"}, {"locrian", "013568A"},
    {"harmonic minor", "023578B"}, {"locrian #6", "013569A"}, {"ionian #5", "024589B"}, {"dorian #4", "023679A"}, {"phrygian dominant", "014578A"}, {"lydian #2", "034679B"}, {"altered bb7", "0134689"},
    {"melodic minor", "023579B"}, {"dorian b2", "013579A"}, {"lydian augmented", "024689B"}, {"lydian dominant", "024679A"}, {"mixolydian b6", "024578A"}, {"locrian #2", "023568A"}, {"altered", "013468A"},
    {"major pentatonic", "02479"}, {"suspended pentatonic", "0257A"}, {"man gong", "0358A"}, {"ritusen", "02579"}, {"minor pentatonic", "0357A"}};
const char *ps_name(int s) { return sc[s < 0 || s >= PS_SCALES ? 0 : s].name; }
int ps_snap(int s, int key, int note)
{
    if (s <= 0 || s >= PS_SCALES) return note;
    for (int d = 0; d < 12; d++) for (int k = -1; k <= 1; k += 2) { int x = note + k * d; if (x >= 0 && x < 128 && strchr(sc[s].notes, "0123456789AB"[(x - key + 120) % 12])) return x; }
    return note;
}
int ps_midi(PsHeld *h, int s, int key, uint8_t *m, int n)
{
    int hi = m[0] & 0xf0, c = m[0] & 15, k = m[1] & 127; if (n < 3) return 1;
    if (hi == 0xb0 && (k == 120 || k == 123)) { memset(h, 0, sizeof *h); return 1; }
    if (hi == 0x90 && m[2]) { if (!h->to[c][k]) { int x = ps_snap(s, key, k); h->to[c][k] = x + 1; h->n[c][x]++; } m[1] = h->to[c][k] - 1; return 1; }
    if (hi == 0xa0) { if (h->to[c][k]) m[1] = h->to[c][k] - 1; return 1; }
    if (hi != 0x80 && hi != 0x90) return 1;
    if (!h->to[c][k]) return !h->n[c][k];                                       /* never begun: unless it would end another */
    int x = h->to[c][k] - 1; h->to[c][k] = 0; m[1] = x; return !--h->n[c][x];   /* two became this one: it ends with the last */
}
/* cents from equal, worked out from the ratios by tools/tunings.py */
static struct { char name[36]; float c[12]; } tn[PT_MAX] = {{"equal", {0}},
#include "pn_tunings.inc"
};
static int count;
int pt_count(void) { if (!count) while (count < PT_MAX && tn[count].name[0]) count++; return count; }
const char *pt_name(int t) { return tn[t < 0 || t >= pt_count() ? 0 : t].name; }
int pt_find(const char *s) { for (int i = pt_count(); --i > 0;) if (!strcmp(tn[i].name, s)) return i; return 0; }
void pt_get(int t, int key, float o[12]) { if (t < 0 || t >= pt_count()) t = 0; for (int i = 0; i < 12; i++) o[i] = tn[t].c[(i - key + 120) % 12] / 100; }
int pt_load(const char *path)
{
    FILE *f = fopen(path, "r"); char l[300]; int got = 0; pt_count(); if (!f) return 0;
    while (count < PT_MAX && fgets(l, sizeof l, f)) {
        char *e = strrchr(l, ':'), *p, *q, *s = l; float c[12]; int i = 0; if (!e) continue; *e = 0; p = e + 1;
        for (; i < 12; i++, p = q) { c[i] = strtof(p, &q); if (q == p || !(fabsf(c[i]) <= 200)) break; }
        if (i < 12) continue;
        while (*s == ' ' || *s == '\t') s++;
        if (!*s || *s == '#') continue;
        snprintf(tn[count].name, sizeof tn[count].name, "%.35s", s); memcpy(tn[count].c, c, sizeof c); count++; got++; }
    fclose(f); return got;
}
