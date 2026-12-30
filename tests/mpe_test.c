/* MPE both ways, on the real code */
#include "../src/pn_midi.h"
#include "../src/pn_scale.h"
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
/* the electronic instruments, played by a DM48X */
static void set(int k, float color, float motion, float tail, float rub) { harp(0); P.model = PW_MODELS + k; for (int i = 0; i < 4; i++) P.own[i] = px_kind[k].set[i].at; if (k < PX_OWN) P.own[0] = color, P.own[1] = motion; if (k == PX_OWN + DM_UNDER) P.own[3] = 0; if (k == PX_OWN + DM_FERAL) P.own[3] = 0; P.tail = tail; P.rub = rub; }
static float loud(void) { double a = 0; for (int i = 24000; i < 48000; i++) a += L[i] * L[i] + R[i] * R[i]; return sqrt(a / 48000); }
static float shine(void) { double a = 0, b = 1e-12; for (int i = 24001; i < 48000; i++) { float d = L[i] - L[i - 1]; a += d * d; b += L[i] * L[i]; } return sqrt(a / b); }        /* where the middle of its spectrum is */
static void electronic(void)
{
    char w[120]; static float one[48000];
#define EK(what, x) (sprintf(w, "%s: %s", px_kind[k].name, what), ok(w, x))
    for (int k = 0; k < PX_KINDS; k++) {
        set(k, .5f, .4f, 0, 0); d3(0xb1, 11, 127); d3(0x91, 60, 90); d3(0xb4, 11, 127); d3(0x94, 67, 90); play(1); play(1); EK("full breath: two notes, in tune", has(60) > .02f && has(67) > .02f && has(61) < .35f * has(60) && has(66) < .35f * has(67));
        d3(0xe4, 127, 127); play(1); EK("a bend moves its own note", has(69) > .02f && (k == PX_MAGNETS || k == PX_OWN + DM_FERAL || has(67) < .5f * has(69)) && has(60) > .02f); d3(0xb4, 11, 6); play(1); play(1); EK("each its own breath", has(60) > 2.5f * has(69));
        d3(0x81, 60, 0); d3(0x84, 67, 0); play(1); play(1); EK("then silence", loud() < 1e-3f);
        float q[2]; for (int h = 0; h < 2; h++) { set(k, .5f, .5f, 0, 0); d3(0xb1, 11, h ? 127 : 30); d3(0x91, 57, 90); play(1); play(1); q[h] = shine(); } sprintf(w, "%s: breath changes the sound, not only the level (x %.2f)", px_kind[k].name, q[1] / q[0]); ok(w, q[1] / q[0] > 1.1f || q[1] / q[0] < .87f);
        for (int h = 0; h < 2; h++) { set(k, .5f, .5f, .3f, h); d3(0xb1, 11, 110); d3(0x91, 60, 90); play(1); if (!h) memcpy(one, L, sizeof one); } EK("one note alone has nothing to rub against", !memcmp(one, L, sizeof one));
        for (int h = 0; h < 2; h++) { set(k, .3f, .1f, .1f, h); d3(0xb1, 11, 127); d3(0x91, 60, 90); d3(0xb4, 11, 127); d3(0x94, 67, 90); play(1); play(1); q[h] = has(48); } sprintf(w, "%s: two notes rubbed make the one between them (%.4f to %.4f)", px_kind[k].name, q[0], q[1]); ok(w, k < PX_OWN ? q[1] > 1.5f * q[0] && q[1] > .004f : q[1] > q[0] * 1.03f);       /* (the patch's engines have a tone there already, an octave under) */
        set(k, 1, 1, .5f, 1); for (int i = 0; i < 4; i++) P.own[i] = 1; P.growl = P.air = P.space = P.bright = 1; srand(k); float top = 0; for (int i = 0; i < 3000; i++) { int c = 1 + rand() % 12; switch (rand() % 4) { case 0: d3(0x90 | c, 36 + rand() % 60, 90); break; case 1: d3(0x80 | c, 36 + rand() % 60, 0); break; case 2: d3(0xb0 | c, 11, rand() & 127); break; default: d3(0xe0 | c, rand() & 127, rand() & 127); } memset(L, 0, 128 * 4); memset(R, 0, 128 * 4); pw_process(&S, &P, L, R, 128); for (int j = 0; j < 128; j++) { if (!(fabsf(L[j]) <= top)) top = fabsf(L[j]); if (L[j] != L[j]) top = 99; } } EK("everything at its worst: finite, and not wild", top > .05f && top <= 1);
    }
    float q[3]; for (int h = 0; h < 3; h++) { set(PX_RADIO, .4f, 0, 0, 0); d3(0xb1, 11, h == 0 ? 20 : h == 1 ? 60 : 127); d3(0x91, 69, 90); play(1); play(1); q[h] = has(69) / loud(); } sprintf(w, "SHORTWAVE: the tone comes out of the static as the breath grows (%.2f, %.2f, %.2f)", q[0], q[1], q[2]); ok(w, q[0] < .15f && q[1] > 2 * q[0] && q[2] > 1.3f * q[1]);
}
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
static void scales(void)
{
    int fine = 1; for (int s = 1; s < PS_SCALES; s++) for (int k = 0; k < 12; k++) for (int n = 0; n < 128; n++) { int x = ps_snap(s, k, n); fine &= x >= 0 && x < 128 && abs(x - n) <= (n < 3 || n > 124 ? 4 : 2) && ps_snap(s, k, x) == x; if (n + 12 < 128 && n > 11 && n < 113) fine &= ps_snap(s, k, n + 12) == x + 12; }
    ok("every note in every scale and key goes to one near by, that stays put", fine);
    ok("the key moves the scale: F# is in G major, goes to F in C", ps_snap(1, 7, 66) == 66 && ps_snap(1, 0, 66) == 65 && ps_snap(1, 7, 65) == 64 && ps_snap(0, 7, 65) == 65);
    PsHeld h = {0}; uint8_t a[3] = {0x90, 60, 90}, b[3] = {0x90, 61, 90}, c[3] = {0x80, 61, 0}, d[3] = {0x80, 60, 0}; int r = ps_midi(&h, 1, 0, a, 3) && ps_midi(&h, 1, 0, b, 3) && b[1] == 60 && !ps_midi(&h, 1, 0, c, 3) && ps_midi(&h, 1, 0, d, 3) && d[1] == 60; ok("two notes that became one end with the last", r);
    uint8_t e[3] = {0x91, 61, 90}, t[3] = {0xa1, 61, 50}, f[3] = {0x81, 61, 0}; ps_midi(&h, 1, 0, e, 3); ps_midi(&h, 0, 5, t, 3); ps_midi(&h, 0, 5, f, 3); ok("the scale changed while a note is held: its end and pressure still find it", e[1] == 60 && t[1] == 60 && f[1] == 60);
    static int on[16][128]; srand(9); fine = 1; memset(&h, 0, sizeof h); static uint8_t src[16][128]; int sc = 0, ky = 0; for (int i = 0; i < 200000; i++) { if (rand() % 50 == 0) sc = rand() % PS_SCALES, ky = rand() % 12; int ch = rand() & 1, n = 40 + rand() % 30; uint8_t m[3] = {(src[ch][n] ? 0x80 : 0x90) | ch, n, 64}; src[ch][n] ^= 1; if (ps_midi(&h, sc, ky, m, 3)) on[ch][m[1]] = (m[0] & 0xf0) == 0x90; }
    for (int ch = 0; ch < 2; ch++) for (int n = 0; n < 128; n++) if (src[ch][n]) { uint8_t m[3] = {0x80 | ch, n, 0}; if (ps_midi(&h, sc, ky, m, 3)) on[ch][m[1]] = 0; } for (int ch = 0; ch < 16; ch++) for (int n = 0; n < 128; n++) fine &= !on[ch][n]; ok("200,000 notes through changing scales: nothing left on", fine);
    int J = pt_find("just, 5-limit"); float q[12]; pt_get(J, 2, q); ok("just thirds and fifths, from the key", J && fabsf(q[6] + .1369f) < 1e-4f && fabsf(q[9] - .0196f) < 1e-4f && q[2] == 0);
    fresh(PZ_AUTO); P.mono = 0; pt_get(pt_find("bayati (2nd 1/4 flat)"), 2, P.tune); m3(0x90, 62, 100); m3(0x90, 64, 100); play(1); ok("a tuning sounds: a quarter flat, the key where it was", has(63.5f) > .01f && has(64) < .003f && has(62) > .01f);
    fresh(PZ_AUTO); pe_init(&E); pe_announce(both, 0); pt_get(pt_find("bayati (2nd 1/4 flat)"), 2, E.tune); ein(0x90, 62, 100); ein(0x90, 64, 100); play(1); ok("and goes out over MPE", has(63.5f) > .01f && has(64) < .003f && has(62) > .01f); ein(0xe0, 0, 96); play(1); ok("with bends on top", has(64.5f) > .01f && has(63) > .01f); 
    FILE *w = fopen("build/tunings.txt", "w"); int was = pt_count(); fprintf(w, "# mine: a remark\nSlen test: 0 0 28 0 49 0 0 -2 0 0 -48 0\r\nshort: 1 2 3\nwild: 0 0 0 0 0 9999 0 0 0 0 0 0\nnan: 0 nan 0 0 0 0 0 0 0 0 0 0\n"); for (int i = 0; i < 200; i++) fprintf(w, "n%d: 0 0 0 0 0 0 0 0 0 0 0 0\n", i); fclose(w);
    pt_load("build/tunings.txt"); pt_get(pt_find("Slen test"), 0, q); ok("tunings from a file: the good lines, and no more than fit", pt_find("Slen test") == was && !pt_find("short") && !pt_find("wild") && !pt_find("nan") && fabsf(q[4] - .49f) < 1e-5f && pt_count() == PT_MAX && !*pt_name(0) == 0);
}
int main(void)
{
    scales();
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
    electronic();
    printf(bad ? "%d FAILED\n" : "all passed\n", bad); return !!bad;
}
