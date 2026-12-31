/* each note of a chord has its own brightness: against the same note alone, and as it goes out over MPE */
#include "../src/pn_midi.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum { SR = 48000 }; static int bad;
static void ok(const char *w, int y, double v) { if (!y) bad++; printf("%s %s (%.3g)\n", y ? "ok  " : "FAIL", w, v); }
static float hz(int m) { return 440 * powf(2, (m - 69) / 12.f); }
static int last[16], heard[16], early, stray;      /* the brightness each channel has, and whether it had it before its first note */
static void to(void *u, int st, int a, int b) { (void)u; const int c = st & 15; if ((st & 0xf0) == 0xb0 && a == 74) last[c] = b; if ((st & 0xf0) == 0x90) { if (last[c] < 0) early++; heard[c]++; } if ((st & 0xf0) == 0xb0 && a == 20) stray++; }
/* n notes, each falling by roll[k] (an amplitude of 1 / h ^ roll); only: that one alone. until: when the others stop */
static void play(int n, const int *note, const float *roll, int only, float until, float shine[PN_VOICES], float *all, Pm *m, float *step)
{
    const PnParams p = {.air = .5f, .gate = .0005f, .listen = 1, .per = .7f, .dark = .1f, .light = 3.1f, .note = only >= 0 ? hz(note[only]) : 0}; Pn *s = malloc(pn_size()); pn_init(s); PmParams mp; pm_defaults(&mp, PM_MPE); if (m) pm_init(m); static float in[512], l[512], r[512]; float amp[4], prev = -1; if (step) *step = 0; for (int i = 0; i < PN_VOICES; i++) shine[i] = 0; *all = 0; int got = 0;
    for (int k = 0; k < n; k++) { float e = 0; for (int h = 1; h * hz(note[k]) < 11000; h++) e += powf(h, -2 * roll[k]); amp[k] = .05f * sqrtf(2 / e); }
    for (int f = 0; f < 110; f++) { const float t0 = f * 512.f / SR; const int over = t0 > until;
        for (int i = 0; i < 512; i++) { double y = 0; const double t = (f * 512 + i) / (double)SR; for (int k = 0; k < n; k++) if ((only < 0 || k == only) && (!over || !k)) for (int h = 1; h * hz(note[k]) < 11000; h++) y += amp[k] * powf(h, -roll[k]) * sin(6.283185307 * fmod(h * (double)hz(note[k]) * t, 1) + h * h * .7 + k); in[i] = y; }
        pn_process(s, &p, in, l, r, 0, 512); PnHeard h = *pn_heard(s); h.n = 0; for (int k = 0; k < PN_VOICES; k++) { h.hz[k] = h.level > 0 && k < n && (only < 0 || k == only) && (!over || !k) ? hz(note[k]) : 0; h.amp[k] = 1; h.n += h.hz[k] > 0; }
        pn_shine(s, &p, &h); if (m) pm_tick(m, &mp, &h, to, 0); if (f >= 60) { got++; for (int k = 0; k < PN_VOICES; k++) shine[k] += h.shine[k]; *all += h.bright; } if (step && f > 40) { if (prev >= 0 && fabsf(h.shine[0] - prev) > *step) *step = fabsf(h.shine[0] - prev); prev = h.shine[0]; } }
    for (int k = 0; k < PN_VOICES; k++) shine[k] /= got; *all /= got; free(s);
}
int main(void)
{
    static const struct { const char *name; int n, note[4]; float roll[4], off; } c[] = {{"a third, the upper one bright", 2, {60, 64}, {1.8f, .5f}, .05f}, {"a third, the lower one bright", 2, {60, 64}, {.5f, 1.8f}, .05f}, {"a triad", 3, {60, 64, 67}, {.5f, 1.8f, 1.1f}, .06f}, {"four", 4, {55, 59, 62, 65}, {1.6f, .6f, 1.2f, .8f}, .08f}, {"a semitone, 20 Hz apart", 2, {64, 65}, {.6f, 1.6f}, .1f}, {"an octave", 2, {60, 72}, {.6f, 1.6f}, .12f}, {"an octave, the upper one bright", 2, {60, 72}, {1.6f, .6f}, .12f}};
    char w[120]; float s[PN_VOICES], a[PN_VOICES], all, one, step; Pm m;
    for (int i = 0; i < (int)(sizeof c / sizeof *c); i++) { play(c[i].n, c[i].note, c[i].roll, -1, 9, s, &all, 0, 0); float off = 0; for (int k = 0; k < c[i].n; k++) { play(c[i].n, c[i].note, c[i].roll, k, 9, a, &one, 0, 0); const float d = fabsf(s[k] - one); if (d > off) off = d; } snprintf(w, sizeof w, "%s: each as bright as it is alone", c[i].name); ok(w, off < c[i].off, off); }
    play(1, c[0].note, c[0].roll, -1, 9, s, &all, 0, 0); ok("one note: all of the sound is its own", s[0] == all, s[0] - all);
    memset(last, -1, sizeof last); memset(heard, 0, sizeof heard); play(3, c[2].note, c[2].roll, -1, 9, s, &all, &m, 0);
    ok("over MPE: a channel a note, each with its own", heard[1] && heard[2] && heard[3] && last[1] > last[3] + 10 && last[3] > last[2] + 10, last[1] - last[2]); ok("the master channel has the whole", abs(last[0] - (int)(all * 127 + .5f)) < 4, last[0]); ok("and a note has it before it starts", !early, early);
    play(2, c[0].note, c[0].roll, -1, .6f, s, &all, &m, &step); ok("when the others stop, the one that is left doesn't jump", step < .25f, step);
    puts(bad ? "FAILED" : "all passed"); return bad > 0;
}
