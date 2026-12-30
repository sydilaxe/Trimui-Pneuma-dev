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
    return bad > 0;
}
