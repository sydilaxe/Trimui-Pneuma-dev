/* chords, as the quick ear hears them: triads, an octave or a twelfth in them, how soon they change; and one note, however loud an overtone of it is, stays one */
#include "../src/pn_bank.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum { SR = 48000 }; static int bad; static float x[SR * 20]; static int at;
static void ok(const char *w, int y, double v) { if (!y) bad++; printf("%s %s (%.3g)\n", y ? "ok  " : "FAIL", w, v); }
static float hz(int m) { return 440 * powf(2, (m - 69) / 12.f); }
static void chord(const int *n, float s, float third) { const int N = s * SR; for (int k = 0; k < 4 && n[k]; k++) for (int h = 1; h < 20 && h * hz(n[k]) < 9000; h++) { const float g = .05f * powf(h, -1.f) * (h == 3 ? third : 1), f = hz(n[k]) * h * (1 + .002f * k); for (int i = 0; i < N; i++) x[at + i] += g * fminf(1, fminf(i, N - i) / 480.f) * sinf(6.2831853f * fmodf(f * i / SR, 1) + h * h + k); } at += N; }
static int has(const Pb *p, int n) { for (int v = 0; v < PB_VOICES; v++) if (p->hz[v] > 0 && fabsf(12 * log2f(p->hz[v] / hz(n))) < .5f) return 1; return 0; }
/* each chord's notes, all of the time but its start: heard; others: not there; the median time until all are */
static void hear(const int (*c)[5], int N, float s, float third, float *heard, float *extra, float *soon)
{
    memset(x, 0, sizeof x); at = 0; for (int i = 0; i < N; i++) chord(c[i], s, third); static Pb p; pb_init(&p); int h = 0, e = 0, t = 0; float first[32]; for (int i = 0; i < N; i++) first[i] = 999;
    for (int i = 0; i + 64 <= at; i += 64) { pb_process(&p, x + i, 64, .05f, .004f); const int k = i / (int)(s * SR); const float ms = (i - k * s * SR) / 48; if (k >= N) break; int n = 0, y = 0; for (; c[k][n]; n++) y += has(&p, c[k][n]); if (y == n && first[k] > 900) first[k] = ms; if (ms < 100 || ms > s * 1000 - 20) continue; h += y; t += n; for (int v = 0; v < PB_VOICES; v++) if (p.hz[v] > 0) { int z = 0; for (int q = 0; q < n; q++) z |= fabsf(12 * log2f(p.hz[v] / hz(c[k][q]))) < .5f; e += !z; } }
    *heard = h / (float)t; *extra = e / (float)t; for (int i = 0; i < N; i++) for (int j = i; j > 0 && first[j] < first[j - 1]; j--) { float q = first[j]; first[j] = first[j - 1]; first[j - 1] = q; } *soon = first[N / 2];
}
int main(void)
{
    static const int tri[][5] = {{60, 64, 67}, {62, 65, 69}, {59, 62, 67}, {57, 60, 64}, {60, 65, 69}, {62, 67, 71}, {64, 67, 72}, {55, 59, 62}}, oct[][5] = {{60, 72}, {55, 67}, {62, 74}, {57, 69}}, twe[][5] = {{55, 74}, {60, 79}, {57, 76}, {62, 81}}, one[][5] = {{60}, {67}, {55}, {72}, {64}, {59}, {76}, {62}}; float h, e, s;
    hear(tri, 8, .4f, 1, &h, &e, &s); ok("triads: their notes", h > .97f, h); ok("and no others", e < .03f, e); ok("all there within 65 ms of the last chord", s < 65, s);
    hear(oct, 4, .6f, 1, &h, &e, &s); ok("an octave is two notes", h > .9f && e < .03f, h); hear(twe, 4, .6f, 1, &h, &e, &s); ok("so is a twelfth", h > .9f && e < .03f, h);
    hear(one, 8, .4f, 1, &h, &e, &s); ok("one note is one", h > .98f && e < .01f, e); hear(one, 8, .4f, 4, &h, &e, &s); ok("with a loud third harmonic too", h > .95f && e < .02f, e);
    /* a harmonica's: the overtones the notes have in common are loud in themselves, and no notes */
    { static const int hc[][5] = {{60, 64, 67}, {64, 67, 72}, {67, 72, 76}, {67, 71, 74}}; memset(x, 0, sizeof x); at = 0; for (int i = 0; i < 4; i++) { const int N = SR / 2; for (int k = 0; k < 3; k++) for (int o = 1; o < 16; o++) { const float f = hz(hc[i][k]) * o * (1 + .0015f * k), g = .05f * powf(o, -.6f) * (f > 900 && f < 2600 ? 1.5f : 1); if (f < 9000) for (int j = 0; j < N; j++) x[at + j] += g * fminf(1, fminf(j, N - j) / 480.f) * sinf(6.2831853f * fmodf(f * j / SR, 1) + o * o + k); } at += N; }
        static Pb p; pb_init(&p); int hi = 0, n = 0; for (int i = 0; i + 64 <= at; i += 64) { pb_process(&p, x + i, 64, .05f, .004f); if (i % (SR / 2) < SR / 10) continue; for (int v = 0; v < PB_VOICES; v++) hi += p.hz[v] > 820; n++; } ok("a harmonica's chords have no made-up high notes, once begun", hi < .002f * n, hi / (float)n); }
    /* reeds that sound together, as recorded from a harmonica: the notes 15 to 22 dB under the sums they make (C#5 E5 G#5 A#5, and three others) */
    { static const int rc[][5] = {{73, 76, 80, 82}, {70, 73, 76}, {61, 66, 70}}; memset(x, 0, sizeof x); at = 0; for (int c = 0; c < 3; c++) { const int N = SR / 2; float f[4]; int n = 0; for (; rc[c][n]; n++) f[n] = hz(rc[c][n]);
            for (int k = 0; k < n; k++) for (int j = 0; j < N; j++) { const float e = fminf(1, fminf(j, N - j) / 480.f), t = j / (float)SR; float y = .012f * sinf(6.2831853f * fmodf(f[k] * t, 1)) + .025f * sinf(6.2831853f * fmodf(2 * f[k] * t, 1) + 1) + .03f * sinf(6.2831853f * fmodf(3 * f[k] * t, 1) + 2); for (int q = k + 1; q < n; q++) y += .06f * sinf(6.2831853f * fmodf((f[k] + f[q]) * t, 1) + q); x[at + j] += e * y; } at += N; }
        static Pb p; pb_init(&p); int got = 0, all = 0, no = 0; for (int i = 0; i + 64 <= at; i += 64) { pb_process(&p, x + i, 64, .05f, .004f); const int c = i / (SR / 2); if (i % (SR / 2) < SR / 10) continue; for (int q = 0; rc[c][q]; q++) got += has(&p, rc[c][q]), all++; for (int v = 0; v < PB_VOICES; v++) if (p.hz[v] > 0) { int z = 0; for (int q = 0; rc[c][q]; q++) z |= fabsf(12 * log2f(p.hz[v] / hz(rc[c][q]))) < .5f; no += !z; } }
        ok("reeds under the sums they make: the notes are found", got > .8f * all, got / (float)all); ok("and not the sums", no < .1f * all, no / (float)all); }
    /* two an octave apart, the upper one 5 dB louder, and one note with a loud second harmonic (two just as loud are too near one note to be sure of) */
    { float y[2]; for (int two = 0; two < 2; two++) { static Pb p; pb_init(&p); memset(x, 0, sizeof x); for (int o = 1; o < 12; o++) for (int j = 0; j < SR / 2; j++) { const float t = j / (float)SR, g = .05f * powf(o, -.8f); x[j] += g * (o == 2 ? 1.6f : 1) * sinf(6.2831853f * fmodf(392 * o * t, 1) + o * o); if (two) x[j] += 1.8f * g * sinf(6.2831853f * fmodf(784.6f * o * t, 1) + o); } for (int i = 0; i + 64 <= SR / 5; i += 64) pb_process(&p, x + i, 64, .05f, .004f); y[two] = pb_twin(&p, 392); } ok("an octave with its upper note the louder: told from one note", y[1] > .8f && y[0] < .5f, y[1] - y[0]); }
    return bad > 0;
}
