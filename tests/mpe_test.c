/* MPE both ways, on the real code */
#include "../src/pn_midi.h"
#include "../src/pn_wind.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static char lg[9000]; static int bad; static PwSynth S; static PwParams P;
static void out(void *u, const uint8_t *m, int n) { (void)u; if (strlen(lg) < 8800) { for (int i = 0; i < n; i++) sprintf(lg + strlen(lg), "%02X", m[i]); strcat(lg, " "); } }
static void both(void *u, const uint8_t *m, int n) { out(u, m, n); pw_midi(&S, &P, m, n); }
static void ok(const char *w, int k) { printf("%s %s\n", k ? "ok  " : "FAIL", w); if (!k) printf("   %s\n", lg); bad += !k; *lg = 0; }
static void m3(int a, int b, int c) { uint8_t m[3] = {a, b, c}; pw_midi(&S, &P, m, (a & 0xe0) == 0xc0 ? 2 : 3); }
static float L[48000], R[48000];
static void play(float s) { memset(L, 0, sizeof L); memset(R, 0, sizeof R); pw_process(&S, &P, L, R, (int)(s * 48000)); }
/* how much of a frequency is in the last 0.3 s */
static float has(float note) { float f = 440 * powf(2, (note - 69) / 12), a = 0, b = 0; int n0 = 24000, n = 14400; for (int i = 0; i < n; i++) { float w = .5f - .5f * cosf(6.2831853f * i / n), t = 6.2831853f * f * i / 48000; a += L[n0 + i] * w * cosf(t); b += L[n0 + i] * w * sinf(t); } return 4 * sqrtf(a * a + b * b) / n; }
static void fresh(int mpe) { pw_init(&S); pw_defaults(&P); P.model = PW_FREE; P.vibrato = P.air = P.space = 0; P.mpe = mpe; P.mono = 1; }
static PnMpe E; static void ein(int a, int b, int c) { uint8_t m[3] = {a, b, c}; pe_in(&E, PZ_AUTO, 2, m, (a & 0xe0) == 0xc0 ? 2 : 3, both, 0); }
/* a DM48X: a channel for each hole, no set-up message, bends of two semitones. Straight in, or through pe_in as MPE and then in */
static int thru; static void d3(int a, int b, int c) { uint8_t m[3] = {a, b, c}; int n = (a & 0xe0) == 0xc0 ? 2 : 3; if (thru) pe_in(&E, PZ_EACH, 2, m, n, both, 0); else pw_midi(&S, &P, m, n); }
static void harp(int t) { thru = t; fresh(t ? PZ_AUTO : PZ_EACH); pe_init(&E); if (t) pe_announce(both, 0); *lg = 0; }
static void dm48x(int t)
{
    const char *pre = t ? "DM48X, sent on as MPE" : "DM48X"; char w[120];
#define OK(what, k) (sprintf(w, "%s: %s", pre, what), ok(w, k))
    harp(t); d3(0xb1, 11, 100); d3(0x91, 60, 90); d3(0xb2, 11, 100); d3(0x92, 67, 90); play(1); OK("a chord on 2 and 3 sounds both", has(60) > .01f && has(67) > .01f);
    d3(0xe2, 127, 127); play(1); OK("a full bend moves its own hole two semitones", has(69) > .01f && has(67) < .003f && has(60) > .01f && has(62) < .003f);
    d3(0xe2, 0, 64); d3(0xe0, 0, 96); play(1); OK("the ribbon on channel 1 moves both", has(61) > .01f && has(68) > .01f && has(60) < .003f && has(67) < .003f);
    d3(0xe0, 0, 64); d3(0xb1, 11, 4); play(1); OK("each hole its own breath", has(67) > 3 * has(60) && has(67) > .01f);
    harp(t); d3(0xb1, 7, 100); d3(0x91, 60, 90); d3(0xb2, 7, 100); d3(0x92, 67, 90); play(1); float a = has(60), b = has(67); d3(0xb1, 7, 0); play(1); OK("CC 7 is breath", a > .01f && b > .01f && has(60) < .1f * a && has(67) > .9f * b);
    harp(t); d3(0xd1, 100, 0); d3(0xd2, 100, 0); d3(0x91, 72, 90); d3(0x92, 72, 90); d3(0x81, 72, 0); play(1); OK("the same note on two holes: one let go, the other stays", has(72) > .01f);
    /* Multich. 1-12: channel 1 is a hole like the others */
    harp(t); d3(0xd0, 100, 0); d3(0x90, 60, 90); d3(0xd1, 100, 0); d3(0x91, 64, 90); d3(0xd2, 100, 0); d3(0x92, 67, 90); play(1); OK("Multich. 1-12, a chord", has(60) > .01f && has(64) > .01f && has(67) > .01f);
    d3(0xe0, 127, 127); play(1); OK("Multich. 1-12, a bend on hole 1 is hole 1's", has(62) > .01f && has(60) < .003f && has(64) > .01f && has(67) > .01f);
    for (int i = 0; i < 40; i++) d3(0x91, 64, 90), d3(0x81, 64, 0);
    d3(0x91, 64, 90); play(1); OK("Multich. 1-12, and still is while it is held, however long", has(62) > .01f && has(64) > .01f && has(67) > .01f);
    /* set to 2-13 while playing: channel 1 is given back, and what it last said as a hole doesn't stay on the others */
    d3(0x80, 60, 0); for (int i = 0; i < 20; i++) d3(0x91, 64, 90), d3(0x81, 64, 0);
    d3(0x91, 64, 90); play(1); OK("from 1-12 to 2-13: no bend left behind", has(64) > .01f && has(67) > .01f && has(66) < .003f);
    d3(0xe0, 0, 96); play(1); OK("from 1-12 to 2-13: the ribbon is everyone's again", has(65) > .01f && has(68) > .01f);
    /* and to one channel */
    d3(0xe0, 0, 64); d3(0x81, 64, 0); d3(0x82, 67, 0); d3(0xd0, 100, 0); d3(0x90, 60, 90); d3(0x90, 64, 90); if (!t) { play(1); OK("then to channel 1 alone: slurred at once", has(64) > .01f && has(60) < .003f); } else *lg = 0;
}
int main(void)
{
    fresh(PZ_AUTO); m3(0xb0, 101, 0); m3(0xb0, 100, 6); m3(0xb0, 6, 8);                       /* a lower zone of 8, and nothing said of bend */
    m3(0xd1, 100, 0); m3(0x91, 60, 90); m3(0xd2, 100, 0); m3(0x92, 67, 90); m3(0xe2, 0x55, 0x45);      /* +1/9.6 of 48: 5 semitones and a bit */
    int b14 = 0x55 | 0x45 << 7; float s2 = (b14 - 8192) / 8192.f * 48; play(1); ok("two notes, one bent: only that one moves", has(60) > .01f && has(67 + s2) > .01f && has(67) < .003f && has(60 + s2) < .003f);
    m3(0xe0, 0, 96); play(1); ok("the master's bend moves both, by its own two semitones", has(61) > .01f && has(68 + s2) > .01f && has(60) < .003f);
    m3(0xe0, 0, 64); m3(0xd1, 4, 0); play(1); float a = has(60), b = has(67 + s2); ok("each note its own breath", b > 3 * a);
    m3(0xb1, 101, 0); m3(0xb1, 100, 0); m3(0xb1, 6, 12); m3(0xe2, 0, 127); play(1); ok("a range told on one member is every member's", has(67 + 12 * (127 * 128 - 8192) / 8192.f) > .01f);
    fresh(PZ_AUTO); m3(0xd0, 100, 0); m3(0x90, 60, 90); m3(0x90, 64, 90); play(1); ok("a plain controller is still one slurred note", has(64) > .01f && has(60) < .003f);
    fresh(PZ_ON); m3(0xb0, 11, 110); m3(0x91, 60, 3); play(1); ok("breath on the master blows notes that have none", has(60) > .01f);
    PnZone z; pz_init(&z); pz_cc(&z, 15, 101, 0); pz_cc(&z, 15, 100, 6); pz_cc(&z, 15, 6, 5); ok("an upper zone", pz_master(&z, PZ_AUTO, 12) == 15 && pz_master(&z, PZ_AUTO, 9) == -1 && pz_range(&z, PZ_AUTO, 12, 2) == 48 && pz_range(&z, PZ_AUTO, 3, 2) == 2);
    /* a DH-100 into MPE, and that MPE into the instrument */
    fresh(PZ_AUTO); pe_init(&E); pe_announce(both, 0); ok("the zone is announced", !strncmp(lg, "B06500 B06406 B00608 ", 21) && S.z.lo == 8);
    ein(0xd0, 90, 0); ein(0x90, 62, 70); ok("horn: bend, breath and tone go before the note", !strcmp(lg, "E10040 D15A B14A40 913E46 ")); ein(0xe0, 0, 96); int x = 8192 + 8192 / 48; char w[20]; sprintf(w, "E1%02X%02X ", (x + 0) & 127, x >> 7); { char *e; unsigned v = strtoul(lg + 2, &e, 16); int got = (v >> 8 & 127) | (v & 127) << 7; ok("a semitone of its bend is a semitone of ours", abs(got - x) <= 1); }
    play(1); ok("and sounds there", has(63) > .01f && has(62) < .003f); ein(0xe0, 0, 64); *lg = 0; ein(0x90, 65, 80); ein(0x80, 62, 0); ok("a slur: the next note has a channel of its own", strstr(lg, "924150") && strstr(lg, "813E00"));
    pe_off(&E, both, 0); *lg = 0; for (int i = 0; i < 12; i++) ein(0x90, 40 + i, 80); int on = 0; for (int i = 0; i < PE_MEMBERS; i++) on += E.m[i].on; ok("twelve notes: the oldest give way", on == PE_MEMBERS); pe_off(&E, both, 0);
    dm48x(0); dm48x(1);
    harp(0); d3(0xb0, 11, 100); d3(0x90, 60, 90); d3(0x90, 64, 90); play(1); ok("DM48X on channel 1 alone: slurred", has(64) > .01f && has(60) < .003f); d3(0xe0, 127, 127); play(1); ok("DM48X on channel 1 alone: bends two semitones", has(66) > .01f && has(64) < .003f);
    P.mono = 0; d3(0xe0, 0, 64); d3(0x90, 67, 90); play(1); ok("DM48X on channel 1 alone, slur off: a chord", has(64) > .01f && has(67) > .01f);
    harp(0); m3(0xb0, 101, 0); m3(0xb0, 100, 6); m3(0xb0, 6, 15); ok("a set-up message, if one comes, is believed", pz_range(&S.z, PZ_EACH, 1, 2) == 48 && pz_master(&S.z, PZ_EACH, 5) == 0);
    fresh(PZ_AUTO); pe_init(&E); pe_in(&E, PZ_AUTO, 2, (uint8_t[]){0xb0, 7, 90}, 3, out, 0); ok("elsewhere CC 7 is still volume, passed on", !strcmp(lg, "B0075A "));
    ok("known by its name", pz_is_dm48("DM48X") && pz_is_dm48("Lekholm dm48 2") && !pz_is_dm48("DM4") && !pz_is_dm48(""));
    /* anything at all: every note begun is ended, on a channel of the zone */
    pe_init(&E); static int held[16][128]; srand(4); int fine = 1; *lg = 0; for (int i = 0; i < 200000; i++) { uint8_t m[3] = {0x80 | (rand() % 0x70), rand() & 127, rand() & 127}; *lg = 0; pe_in(&E, rand() % 4, 2, m, (m[0] & 0xe0) == 0xc0 ? 2 : 3, out, 0); for (char *q = lg; *q;) { unsigned a1, a2; if (sscanf(q, "%2x%2x", &a1, &a2) == 2) { if ((a1 & 0xf0) == 0x90) fine &= (a1 & 15) >= 1 && (a1 & 15) <= 8 && !held[a1 & 15][a2]++; if ((a1 & 0xf0) == 0x80) held[a1 & 15][a2]--; } q = strchr(q, ' ') + 1; } }
    *lg = 0; pe_off(&E, out, 0); for (char *q = lg; *q; q = strchr(q, ' ') + 1) { unsigned a1, a2; sscanf(q, "%2x%2x", &a1, &a2); held[a1 & 15][a2]--; } int left = 0; for (int i = 0; i < 16; i++) for (int k = 0; k < 128; k++) left += held[i][k] != 0; ok("200,000 random messages: nothing doubled, nothing left on", fine && !left);
    printf(bad ? "%d FAILED\n" : "all passed\n", bad); return !!bad;
}
