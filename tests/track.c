/* the quick pitch detector: how soon a new note is there, and that breath, a room or a note dying away don't lose it or keep the last one */
#include "../src/pn_track.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum { SR = 48000 }; static int bad; static float x[SR * 20]; static double ph; static int at;
static void ok(const char *w, int y, double v) { if (!y) bad++; printf("%s %s (%.3g)\n", y ? "ok  " : "FAIL", w, v); }
static void note(float f, float s, float a0, float a1) { int n = s * SR; for (int i = 0; i < n; i++) { float y = 0; for (int h = 1; h < 16 && h * f < 10000; h++) y += sinf(6.2831853f * (float)fmod(h * ph, 1)) * powf(h, -.8f); x[at++] = .4f * y * (a0 + (a1 - a0) * i / n); ph = fmod(ph + f / SR, 1); } }
static void breath(float a) { float z = 0; for (int i = 0; i < at; i++) { float w = rand() / (float)RAND_MAX * 2 - 1; x[i] += a * (w + z); z = w; } }
int main(void)
{
    static const float f[] = {262, 330, 196, 392, 294, 587, 440, 220, 247, 494, 415, 831, 349, 523}; const int N = sizeof f / sizeof *f; float worst[2] = {0}, all[2] = {0}, right[2] = {0};
    for (int k = 0; k < 2; k++) { at = 0; ph = 0; for (int i = 0; i < N; i++) note(f[i], .3f, .25f, .25f); breath(k ? .06f : .001f); Pt p; pt_start(&p); int got = 0, i0 = -1, n = 0;
        for (int i = 0; i + 64 <= at; i += 64) { pt_track(&p, x + i, 64, .004f); const int j = i / (int)(.3f * SR), hit = p.out > 0 && fabsf(log2f(p.out / f[j < N ? j : N - 1])) < .04f; if (j != i0) i0 = j, got = 0; const float ms = (i - j * .3f * SR) / 48; if (hit && !got) got = 1, all[k] += ms / N, worst[k] = ms > worst[k] ? ms : worst[k]; if (ms > 60) n++, right[k] += hit; } right[k] /= n; }
    ok("slurred notes, clean: each there within 40 ms", worst[0] < 40, worst[0]); ok("20 ms or less, most of them", all[0] < 20, all[0]); ok("and right from then on", right[0] > .995f, right[0]); ok("the same through much breath, octaves up too", right[1] > .97f && worst[1] < 130, right[1]);
    /* dying away under the gate: held to 60 % of it, and no further */
    at = 0; note(262, 3, .06f, 0); { Pt p; pt_start(&p); float held = 1; int gone = 0; for (int i = 0; i + 64 <= at; i += 64) { pt_track(&p, x + i, 64, .02f); if (p.out > 0) held = p.rms; gone = p.out <= 0; } ok("a note that dies away is held a little under the gate, then gone", held < .016f && held > .008f && gone, held); }
    /* a low note whose overtones are strong is not its octave, with breath or without */
    for (int k = 0; k < 3; k++) { at = 0; for (int i = 0; i < SR * 4; i++) x[at++] = .03f * sinf(6.2831853f * 131 * i / SR) + .1f * sinf(6.2831853f * 262 * i / SR) + .03f * sinf(6.2831853f * 393 * i / SR) + .06f * sinf(6.2831853f * 524 * i / SR); breath(.03f * k); Pt p; pt_start(&p); int n = 0, y = 0; for (int i = 0; i + 64 <= at; i += 64) { pt_track(&p, x + i, 64, .004f); if (i > 6000) n++, y += fabsf(log2f((p.out + 1) / 131)) < .05f; } ok("a low note with a loud octave in it stays low", y > .98f * n, y / (float)n); }
    /* a muted reed with a flutter: its third harmonic ten times its first; and with the player's range told */
    for (int k = 0; k < 2; k++) { at = 0; for (int i = 0; i < SR * 2; i++) { double t = i / (double)SR; float a = 1 + .45f * sinf(6.2831853f * (float)fmod(88 * t, 1)); x[at++] = a * (.012f * sinf(6.2831853f * (float)fmod(490 * t, 1)) + .02f * sinf(6.2831853f * (float)fmod(980 * t, 1)) + .11f * sinf(6.2831853f * (float)fmod(1470 * t, 1))); } breath(.004f); Pt p; pt_start(&p); p.solo = 1; if (k) p.lo = 120, p.hi = 2400; int n = 0, y = 0; for (int i = 0; i + 64 <= at; i += 64) { pt_track(&p, x + i, 64, .004f); if (i > 6000) n++, y += fabsf(log2f((p.out + 1) / 490)) < .05f; } ok(k ? "the same, told it is a harmonica" : "a muted, fluttering reed is its own note, not its loud third harmonic", y > .95f * n, y / (float)n); }
    /* a reed's first harmonic gone before its second, as it dies away: no octave */
    { at = 0; for (int i = 0; i < SR; i++) { const float t = i / (float)SR, a = t < .6f ? 1 : expf(-(t - .6f) * 26), b = t < .6f ? 1 : expf(-(t - .6f) * 9); x[at++] = .1f * a * sinf(6.2831853f * (float)fmod(659. * i / SR, 1)) + .07f * b * sinf(6.2831853f * (float)fmod(1318. * i / SR, 1)); } breath(.0006f); Pt p; pt_start(&p); int up = 0; for (int i = 0; i + 64 <= at; i += 64) { pt_track(&p, x + i, 64, .004f); up += p.out > 1200; } ok("a reed dying away doesn't end an octave up", up < 8, up); }
    /* far leaps: no notes in between that nobody plays */
    { static const float g[] = {262, 784, 330, 1047, 294, 880, 392, 1175}; at = 0; ph = 0; for (int i = 0; i < 8; i++) note(g[i], .2f, .25f, .25f); breath(.04f); Pt p; pt_start(&p); int false_ = 0; for (int i = 0; i + 64 <= at; i += 64) { pt_track(&p, x + i, 64, .004f); int y = p.out <= 0; for (int k = 0; k < 8; k++) y |= fabsf(log2f(p.out / g[k])) < .05f; false_ += !y; } ok("wide leaps: no slides through notes in between", false_ < 12, false_); }
    return bad > 0;
}
