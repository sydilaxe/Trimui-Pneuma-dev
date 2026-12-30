/* the filter by itself: each model, each shape; what it does to a tone, that it sings only where it should, that nothing runs away or clicks, and its follower */
#include "../src/pn_filt.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static float l[96000], r[96000], key[96000]; static Pl s; static int bad;
static void ok(const char *m, const char *sh, const char *what, int y, double v) { if (!y) bad++, printf("FAIL %s %s: %s (%.4g)\n", m, sh, what, v); }
static void run(const PlParams *P, const float *k, int n, int on) { for (int i = 0; i < n; i += 64) pl_process(&s, P, k ? k + i : NULL, 0, 0, on, 0, l + i, r + i, 64); }
static double part(const float *x, int n, double f) { double a = 0, b = 0; for (int i = 0; i < n; i++) { double w = .5 - .5 * cos(2 * M_PI * i / n); a += w * x[i] * cos(2 * M_PI * f * i / 48000), b += w * x[i] * sin(2 * M_PI * f * i / 48000); } return 4 * sqrt(a * a + b * b) / n; }
static void tone(double f, double amp) { for (int i = 0; i < 96000; i++) l[i] = r[i] = amp * sin(2 * M_PI * f * i / 48000); }
static double gain(PlParams *P, double f) { pl_init(&s); tone(f, .002); run(P, NULL, 48000, 1); return 20 * log10(part(l + 24000, 24000, f) / .002 + 1e-9); }
int main(void)
{
    for (int m = 0; m < PL_N; m++) for (int sh = 0; sh < PS_N; sh++) {
        if (pl_shape(m, sh) != sh) continue; const char *M = pl_models[m], *S = pl_shapes[sh]; const float at = log2f(1000 / pl_hz(m, 0)) / log2f(pl_hz(m, 1) / pl_hz(m, 0)); PlParams P = {.model = m, .shape = sh, .tone = 1, .cut = at};
        double lo = gain(&P, 60), mid = gain(&P, 1000), a = gain(&P, 4000), b = gain(&P, 8000), c = gain(&P, 250), d = gain(&P, 125); const int four = sh == PS_LOW || sh == PS_HIGH;
        if (sh == PS_LOW || sh == PS_LOW2) ok(M, S, "whole below", lo > -3 && lo < 1, lo), ok(M, S, "its slope", four ? a - b > 19 && a - b < 27 : a - b > 10 && a - b < 14, a - b);
        if (sh == PS_HIGH || sh == PS_HIGH2) ok(M, S, "whole above", b > -2 && b < 1, b), ok(M, S, "its slope", (four && c - d > 10) || (c - d > 5 && c - d < 14), c - d);
        if (sh == PS_BAND) ok(M, S, "in between", mid > lo + 8 && mid > b + 8, mid); if (sh == PS_NOTCH) ok(M, S, "a hole", mid < -40, mid);
        double was = mid; for (int q = 1; q < 4; q++) { P.res = q * .25f; double now = gain(&P, 1000); if (sh != PS_NOTCH && sh != PS_PHASE) ok(M, S, "more resonance, more of it", now > was, now - was); was = now; }
        P.res = 1; pl_init(&s); memset(l, 0, sizeof l); memset(r, 0, sizeof r); l[0] = r[0] = .5f; run(&P, NULL, 96000, 1); double e = 0; for (int i = 84000; i < 96000; i++) e += l[i] * l[i]; e = sqrt(e / 12000);
        if (sh != PS_NOTCH && sh != PS_PHASE) ok(M, S, "sings by itself, or doesn't", m == PL_SEM || m == PL_SERGE || m == PL_LOWER || m == PL_DIODE ? e < 1e-3 : e > .03 && e < .45, e);
        /* anything at all */
        double top = 0; int no = 0; pl_init(&s); for (int t = 0; t < 120; t++) { PlParams R = {.model = m, .shape = sh, .tone = 1, .cut = rand() % 1001 / 1000.f, .res = rand() % 3 ? 1 : .3f, .drive = rand() % 2 ? 0 : 1, .follow = rand() % 3 - 1, .env = rand() % 3 - 1, .track = 1}; for (int i = 0; i < 2048; i++) l[i] = r[i] = t % 4 ? .6f * (rand() / (float)RAND_MAX - .5f) : i / 200 % 2 ? .9f : -.9f; memcpy(key, l, 2048 * 4); pl_process(&s, &R, key, 0, 50 + rand() % 3000, rand() % 4 > 0, rand() % 2, l, r, 2048); for (int i = 0; i < 2048; i++) { no |= !(fabsf(l[i]) < 1e6f); if (fabsf(l[i]) > top) top = fabsf(l[i]); } }
        ok(M, S, "nothing runs away", !no && top < 4, top);
        /* a tone while the cutoff goes up and down with the envelope: no clicks, which are everywhere at once */
        if (sh == PS_LOW || sh == PS_LOW2 || sh == PS_BAND) { PlParams R = {.model = m, .shape = sh, .tone = 1, .cut = at, .res = .3f, .env = .4f, .attack = .5f, .decay = .5f}; pl_init(&s); tone(100, .05); for (int i = 0; i < 96000; i += 64) pl_process(&s, &R, NULL, 0, 0, 1, i % 12800 == 0, l + i, r + i, 64); double w = 0; for (int f = 6000; f < 12000; f += 250) { double x = part(l + 24000, 48000, f); if (x > w) w = x; } ok(M, S, "no clicks as it moves", w < .05 * 3e-3, 20 * log10(w / .05 + 1e-9)); }
    }
    /* the follower: opens with the loudness, as far for a quiet mic as for a loud one, at the speeds asked */
    double at[2][3]; for (int q = 0; q < 2; q++) { const float amp = q ? .02f : .5f; PlParams P = {.model = PL_SEM, .shape = PS_LOW2, .cut = .3f, .follow = .8f, .up = .3f, .down = .6f}; pl_init(&s); for (int i = 0; i < 96000; i++) key[i] = (i < 48000 ? amp : .02f * amp) * sinf(2 * (float)M_PI * 220 * i / 48000);
        for (int i = 0; i < 96000; i += 64) { memcpy(l, key + i, 256); memcpy(r, l, 256); pl_process(&s, &P, key + i, 0, 220, 1, 0, l, r, 64); if (i / 64 == 5) at[q][0] = s.fol; if (i / 64 == 740) at[q][1] = s.fol; if (i / 64 == 1490) at[q][2] = s.fol; } }
    ok("follower", "", "opens, and falls back", at[0][0] < .85 && at[0][1] > .9 && at[0][2] < .3, at[0][2]); ok("follower", "", "the same for a quiet mic", fabs(at[0][1] - at[1][1]) < .05 && fabs(at[0][2] - at[1][2]) < .1, at[1][1]);
    /* the drive: before a low filter its harmonics go, after it they stay; the preamp has even ones too; no standing offset; and one side worked out for both is what two would be */
    double h[2][2][2]; for (int k = 0; k < PV_N; k++) for (int a = 0; a < 2; a++) { PlParams P = {.model = PL_SEM, .shape = PS_LOW2, .cut = .3f, .drive = .6f, .kind = k, .after = a, .tone = 1}; pl_init(&s); tone(220, .15); run(&P, NULL, 48000, 1); double f = part(l + 24000, 24000, 220), dc = 0; h[k][a][0] = 20 * log10(part(l + 24000, 24000, 660) / f), h[k][a][1] = 20 * log10(part(l + 24000, 24000, 440) / f + 1e-9); for (int i = 24000; i < 48000; i++) dc += l[i]; ok("drive", pl_drives[k], "no offset", fabs(dc / 24000) < 1e-3, dc / 24000); ok("drive", pl_drives[k], "about as loud", f > .04 && f < .4, f); ok("drive", pl_drives[k], "one side for both", !memcmp(l, r, 48000 * 4), 0); }
    for (int k = 0; k < PV_N; k++) ok("drive", pl_drives[k], "after the filter, not before it", h[k][1][0] > h[k][0][0] + 6, h[k][1][0] - h[k][0][0]); ok("drive", "preamp", "even harmonics, which soft has not", h[PV_PREAMP][1][1] > -40 && h[PV_SOFT][1][1] < -80, h[PV_PREAMP][1][1]);
    { static float two[48000]; PlParams P = {.model = PL_MOOG, .cut = .5f, .res = .6f, .drive = .5f, .kind = PV_PREAMP, .tone = 1}; pl_init(&s); tone(150, .2); run(&P, NULL, 48000, 1); memcpy(two, l, sizeof two); pl_init(&s); tone(150, .2); for (int i = 0; i < 48000; i++) r[i] *= .5f; run(&P, NULL, 48000, 1); double e = 0; for (int i = 0; i < 48000; i++) e = fmax(e, fabs(two[i] - l[i])); ok("one side for both", "", "as two would be", e < 1e-6, e); }
    { PlParams P = {.model = PL_CEM, .cut = .6f, .drive = .5f, .kind = PV_PREAMP, .tone = 1}; pl_init(&s); tone(100, .1); for (int i = 0; i < 96000; i += 64) { P.after = i / 9600 & 1; pl_process(&s, &P, NULL, 0, 0, 1, 0, l + i, r + i, 64); } double j = 0; for (int i = 1; i < 96000; i++) j = fmax(j, fabs(l[i] - l[i - 1])); ok("drive", "", "no jump as it changes places", j < .06, j); }
    if (!bad) printf("ok   the filter: %d models, each shape: slopes, resonance, nothing runs away or clicks; its drive, before and after; its follower\n", PL_N); return bad > 0;
}
