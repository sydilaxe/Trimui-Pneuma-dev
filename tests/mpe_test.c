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
    /* anything at all: every note begun is ended, on a channel of the zone */
    static int held[16][128]; srand(4); int fine = 1; *lg = 0; for (int i = 0; i < 200000; i++) { uint8_t m[3] = {0x80 | (rand() % 0x70), rand() & 127, rand() & 127}; *lg = 0; pe_in(&E, rand() % 3, 2, m, (m[0] & 0xe0) == 0xc0 ? 2 : 3, out, 0); for (char *q = lg; *q;) { unsigned a1, a2; if (sscanf(q, "%2x%2x", &a1, &a2) == 2) { if ((a1 & 0xf0) == 0x90) fine &= (a1 & 15) >= 1 && (a1 & 15) <= 8 && !held[a1 & 15][a2]++; if ((a1 & 0xf0) == 0x80) held[a1 & 15][a2]--; } q = strchr(q, ' ') + 1; } }
    *lg = 0; pe_off(&E, out, 0); for (char *q = lg; *q; q = strchr(q, ' ') + 1) { unsigned a1, a2; sscanf(q, "%2x%2x", &a1, &a2); held[a1 & 15][a2]--; } int left = 0; for (int i = 0; i < 16; i++) for (int k = 0; k < 128; k++) left += held[i][k] != 0; ok("200,000 random messages: nothing doubled, nothing left on", fine && !left);
    printf(bad ? "%d FAILED\n" : "all passed\n", bad); return !!bad;
}
