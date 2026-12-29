/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "pn_mpe.h"
#include <math.h>
#include <string.h>
#include <strings.h>
void pz_init(PnZone *z) { memset(z, 0, sizeof *z); for (int i = 0; i < 16; i++) z->range[i] = -1, z->msb[i] = z->lsb[i] = 127; z->since = 255; }
static int hole(const PnZone *z) { return z->one || z->since < PZ_RECENT; }
int pz_note(PnZone *z, int c, int k, int on)
{
    int was = hole(z);
    if (c) { if (on && z->since < 255) z->since++; } else if (on) z->one = k + 1, z->since = 0; else if (z->one == k + 1) z->one = z->since = 0;
    return was - hole(z);
}
void pz_quiet(PnZone *z) { if (z->one) z->one = z->since = 0; }
int pz_breath(int how, int cc) { return cc == 2 || cc == 11 || (cc == 7 && how == PZ_EACH); }
int pz_is_dm48(const char *s) { for (; *s; s++) if (!strncasecmp(s, "DM48", 4)) return 1; return 0; }
int pz_cc(PnZone *z, int c, int cc, int v)
{
    if (cc == 101) { z->msb[c] = v; return 1; } if (cc == 100) { z->lsb[c] = v; return 1; } if (cc == 98 || cc == 99) { z->msb[c] = z->lsb[c] = 127; return 1; }
    if (cc != 6 && cc != 38) return 0;
    if (cc == 38 || z->msb[c]) return 1;
    if (z->lsb[c] == 6 && (c == 0 || c == 15)) { if (v > 15) v = 15;                   /* the newer zone takes the channels it needs */
        if (c == 0) { z->lo = v; if (z->hi > 14 - v) z->hi = v > 13 ? 0 : 14 - v; } else { z->hi = v; if (z->lo > 14 - v) z->lo = v > 13 ? 0 : 14 - v; }
        for (int i = 0; i < 16; i++) z->range[i] = -1; }
    else if (z->lsb[c] == 0) { z->range[c] = v; int m = pz_master(z, PZ_AUTO, c); if (m >= 0 && m != c) for (int i = 0; i < 16; i++) if (i != m && pz_master(z, PZ_AUTO, i) == m) z->range[i] = v; }   /* one member speaks for all */
    return 1;
}
int pz_master(const PnZone *z, int how, int c)
{
    int lo = z->lo, hi = z->hi; if (how == PZ_OFF) return -1;
    if (how == PZ_EACH && !lo && !hi) return hole(z) ? -1 : 0;
    if (how == PZ_ON && !lo && !hi) lo = 15;
    if (lo && c <= lo) return 0;
    if (hi && c >= 15 - hi) return 15;
    return -1;
}
float pz_range(const PnZone *z, int how, int c, float plain)
{
    if (z->range[c] >= 0) return z->range[c];
    int m = pz_master(z, how, c); return m < 0 || (how == PZ_EACH && !z->lo && !z->hi) ? plain : m == c ? 2 : 48;
}
void pe_init(PnMpe *s) { memset(s, 0, sizeof *s); pz_init(&s->z); for (int i = 0; i < 16; i++) s->tone[i] = .5f; }
static void rpn(int c, int n, int v, PeSend f, void *u) { uint8_t m[6][3] = {{0xb0 | c, 101, 0}, {0xb0 | c, 100, n}, {0xb0 | c, 6, v}, {0xb0 | c, 38, 0}, {0xb0 | c, 101, 127}, {0xb0 | c, 100, 127}}; for (int i = 0; i < 6; i++) f(u, m[i], 3); }
void pe_announce(PeSend f, void *u) { rpn(0, 6, PE_MEMBERS, f, u); rpn(0, 0, 2, f, u); for (int i = 1; i <= PE_MEMBERS; i++) rpn(i, 0, 48, f, u); }
static void end(PnMpe *s, int i, int vel, PeSend f, void *u) { if (!s->m[i].on) return; uint8_t m[3] = {0x81 + i, s->m[i].note, vel}; f(u, m, 3); s->m[i].on = 0; s->m[i].age = ++s->t; }
void pe_off(PnMpe *s, PeSend f, void *u) { pz_quiet(&s->z); for (int i = 0; i < PE_MEMBERS; i++) end(s, i, 64, f, u); }
/* what a held note's channel should be saying now, where it has changed */
static void tell(PnMpe *s, int i, int how, float plain, PeSend f, void *u)
{
    int c = s->m[i].ch, k = s->m[i].note, g = pz_master(&s->z, how, c); if (g == c) g = -1;
    float b = s->bend[c] * pz_range(&s->z, how, c, plain) + (g >= 0 ? s->bend[g] * pz_range(&s->z, how, g, plain) : 0) + s->tune[k % 12], w = 8192 + b / 48 * 8192; int x = w < 0 ? 0 : w > 16383 ? 16383 : (int)lrintf(w);
    float p = s->key[c][k] > 0 ? s->key[c][k] : s->seen[c] ? s->breath[c] : g >= 0 && s->seen[g] ? s->breath[g] : s->vel[c] / 127.f; int y = (int)lrintf(p * 127);
    float tn = s->tone[c] + (g >= 0 ? s->tone[g] - .5f : 0); int t = (int)lrintf((tn < 0 ? 0 : tn > 1 ? 1 : tn) * 127);
    if (x != s->m[i].bend) { uint8_t m[3] = {0xe1 + i, x & 127, x >> 7}; s->m[i].bend = x; f(u, m, 3); }
    if (y != s->m[i].press) { uint8_t m[2] = {0xd1 + i, y}; s->m[i].press = y; f(u, m, 2); }
    if (t != s->m[i].tone) { uint8_t m[3] = {0xb1 + i, 74, t}; s->m[i].tone = t; f(u, m, 3); }
}
void pe_in(PnMpe *s, int how, float plain, const uint8_t *b, int n, PeSend f, void *u)
{
    if (n < 2 || b[0] >= 0xf0) return;
    int hi = b[0] & 0xf0, c = b[0] & 15;
    if (hi == 0x90 && n > 2 && b[2]) {
        int r = pz_note(&s->z, c, b[1], 1); if (r && how == PZ_EACH) { if (r > 0) s->bend[0] = 0, s->tone[0] = .5f;             /* what it said as a hole was its own */
            for (int q = 0; q < PE_MEMBERS; q++) if (s->m[q].on) tell(s, q, how, plain, f, u); }
        int i = -1; for (int q = 0; q < PE_MEMBERS; q++) if (s->m[q].on && s->m[q].ch == c && s->m[q].note == b[1]) end(s, q, 64, f, u);
        for (int q = 0; q < PE_MEMBERS; q++) if (!s->m[q].on && (i < 0 || s->m[q].age < s->m[i].age)) i = q;       /* the longest silent, so no tail is bent */
        if (i < 0) { i = 0; for (int q = 1; q < PE_MEMBERS; q++) if (s->m[q].age < s->m[i].age) i = q; end(s, i, 64, f, u); }
        s->vel[c] = b[2]; s->key[c][b[1]] = 0; s->m[i].on = 1; s->m[i].ch = c; s->m[i].note = b[1]; s->m[i].age = ++s->t; s->m[i].bend = s->m[i].press = s->m[i].tone = -1;
        tell(s, i, how, plain, f, u); uint8_t m[3] = {0x91 + i, b[1], b[2]}; f(u, m, 3); return;                      /* its bend, breath and tone first */
    }
    if (hi == 0x80 || hi == 0x90) { pz_note(&s->z, c, b[1], 0); for (int q = 0; q < PE_MEMBERS; q++) if (s->m[q].on && s->m[q].ch == c && s->m[q].note == b[1]) end(s, q, hi == 0x80 && n > 2 ? b[2] : 64, f, u); return; }
    if (hi == 0xc0) { uint8_t m[2] = {0xc0, b[1]}; f(u, m, 2); return; }
    if (hi == 0xd0) s->seen[c] = 1, s->breath[c] = b[1] / 127.f;
    else if (n < 3) return;
    else if (hi == 0xa0) s->key[c][b[1]] = b[2] / 127.f;
    else if (hi == 0xe0) s->bend[c] = ((b[1] | b[2] << 7) - 8192) / 8192.f;
    else if (b[1] == 120 || b[1] == 123) { pe_off(s, f, u); return; }
    else if (pz_cc(&s->z, c, b[1], b[2])) return;
    else if (pz_breath(how, b[1])) s->seen[c] = 1, s->breath[c] = b[2] / 127.f;
    else if (b[1] == 74) s->tone[c] = b[2] / 127.f;
    else { uint8_t m[3] = {0xb0, b[1], b[2]}; f(u, m, 3); return; }                                                   /* the rest is for the whole zone */
    for (int q = 0; q < PE_MEMBERS; q++) if (s->m[q].on) tell(s, q, how, plain, f, u);
}
