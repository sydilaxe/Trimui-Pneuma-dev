/* s sounds, voices and brightness: that each says what it should, soon enough, and nothing where it shouldn't */
#include "../src/pn_hiss.h"
#include "../src/pn_split.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum { SR = 48000 }; static int bad; static float x[SR * 40];
static void ok(const char *w, int y, double v) { if (!y) bad++; printf("%s %s (%.3g)\n", y ? "ok  " : "FAIL", w, v); }
static float rnd(void) { return rand() / (float)RAND_MAX * 2 - 1; }
static void level(float *y, int n, float a) { double e = 0; for (int i = 0; i < n; i++) e += y[i] * y[i]; a /= sqrt(e / n + 1e-20); for (int i = 0; i < n; i++) y[i] *= a; }
static void vowel(float *y, int n, float f, float tilt, float a) { static const float F[3] = {600, 1300, 2600}, g[3] = {1, .6f, .35f}, b[3] = {70, 90, 130}; float t[SR]; memset(t, 0, sizeof t); for (int h = 1; h * f < 9000; h++) { float u = .01f; for (int k = 0; k < 3; k++) u += g[k] / sqrtf(1 + powf((h * f - F[k]) / b[k], 2)); u *= powf(h, -tilt); for (int i = 0; i < n; i++) t[i] += u * sinf(6.2831853f * fmodf(h * f * i / SR, 1) + h * h); } level(t, n, a); for (int i = 0; i < n; i++) y[i] += t[i] * fminf(1, fminf(i, n - i) / 240.f); }       /* no click where it starts or ends */
static void noise(float *y, int n, float lo, float hi, float a) { float t[SR], z[4] = {0}, gl = 1 - expf(-6.2832f * hi / SR), gh = 1 - expf(-6.2832f * lo / SR); for (int i = 0; i < n; i++) { float v = rnd(); z[0] += (v - z[0]) * gl; z[1] += (z[0] - z[1]) * gl; v = z[1]; z[2] += (v - z[2]) * gh; v -= z[2]; z[3] += (v - z[3]) * gh; t[i] = v - z[3]; } level(t, n, a); for (int i = 0; i < n; i++) y[i] += t[i]; }
int main(void)
{
    const int H = SR / 4, B = 64; Ph p; float s[8], u[8], on = 0, off = 0; memset(&p, 0, sizeof p);
    /* vowel s vowel sh vowel z silence vowel */
    for (int k = 0; k < 8; k++) { if (!(k & 1) && k < 6) vowel(x + k * H, H, 130, 1, .1f); if (k == 1) noise(x + k * H, H, 5000, 11000, .04f); if (k == 3) noise(x + k * H, H, 2500, 7000, .05f); if (k == 5) vowel(x + k * H, H, 130, 1, .05f), noise(x + k * H, H, 5000, 11000, .03f); if (k == 7) vowel(x + k * H, H, 130, 1, .1f); }
    for (int i = 0; i < 8 * H; i += B) { ph_process(&p, x + i, B, 130, .5f, .004f, NULL); int k = i / H; if (i % H > H / 2 && i % H < H * 9 / 10) s[k] = p.s, u[k] = p.u; if (k == 1 && !on && p.u > .5f) on = (i - H + B) * 1000.f / SR; if (k == 2 && !off && p.u < .5f) off = (i - 2 * H + B) * 1000.f / SR; }
    if (getenv("V")) for (int k = 0; k < 8; k++) printf("%.2f ", s[k]); ok("s and sh are heard, a vowel and silence aren't", s[1] > .9f && s[3] > .9f && s[0] < .1f && s[2] < .1f && s[6] < .1f, s[3]); ok("a z is both: some of an s, over a voice", s[5] > .15f && u[5] < .3f, s[5]); ok("no voice under s and sh", u[1] > .9f && u[3] > .9f && u[0] < .1f && u[4] < .1f, u[3]);
    ok("within 15 ms, and over within 15 ms", on > 0 && on < 15 && off > 0 && off < 15, on > off ? on : off);
    { float m = 0; Ph q; memset(&q, 0, sizeof q); for (int i = 0; i < 8 * H; i += B) { ph_process(&q, x + i, B, 130, 0, .004f, NULL); if (q.s > m) m = q.s; } ok("at 0 it hears none", m == 0, m); }
    /* reeds and strings, notes one after another: each with its own start, none of them an s */
    { int n = 0, w = 0; memset(&p, 0, sizeof p); memset(x, 0, sizeof x); for (int k = 0; k < 40; k++) { vowel(x + k * H, H, 110 * powf(2, (k * 7 % 25) / 12.f), k % 3 ? .9f : 1.4f, .1f); for (int i = 0; i < H; i++) x[k * H + i] *= fminf(1, i / 480.f) * (k % 2 ? 1 : expf(-i / 6000.f)); } for (int i = 0; i < 40 * H; i += B) { ph_process(&p, x + i, B, 110 * powf(2, (i / H * 7 % 25) / 12.f), .5f, .004f, NULL); if (p.s > .5f && !w) n++; w = p.s > .5f; } ok("forty notes one after another: no s among them", n == 0, n); }
    /* bursts under a chord */
    { int n = 0, w = 0; memset(&p, 0, sizeof p); memset(x, 0, sizeof x); for (int k = 0; k < 8; k++) { for (int c = 0; c < 3; c++) vowel(x + k * SR / 2, SR / 2, c == 0 ? 165 : c == 1 ? 208 : 247, 1.1f, .06f); noise(x + k * SR / 2 + SR / 4, SR / 20, 4000, 10000, .045f); } for (int i = 0; i < 4 * SR; i += B) { ph_process(&p, x + i, B, 165, .5f, .004f, NULL); if (p.s > .5f && !w) n++; w = p.s > .5f; } ok("eight bursts of hiss under a chord are found", n == 8, n); }
    /* brightness: the tone's, not the note's */
    { Pn *a = malloc(pn_size()); pn_init(a); PnParams P = {.air = .5f, .gate = .004f, .listen = 1}; static const float f0[8] = {98, 392, 147, 262, 110, 330, 196, 440}; float L[512], R[512]; double low[3] = {0}, high[3] = {0}; int nl = 0, nh = 0; static float y[SR];
        for (int r = 0; r < 96; r++) { int t = r % 3, f = (r * 5 / 3) % 8; memset(y, 0, sizeof y); vowel(y, SR / 2, f0[f], 1.7f - .55f * t, .1f); float b = 0; int c = 0; for (int i = 0; i + 512 <= SR / 2; i += 512) { pn_process(a, &P, y + i, L, R, 0, 512); if (i > SR / 4) b += pn_heard(a)->bright, c++; } if (r < 36) continue; if (f0[f] < 200) low[t] += b / c, nl += !t; else high[t] += b / c, nh += !t; }
        for (int t = 0; t < 3; t++) low[t] /= nl, high[t] /= nh; ok("a brighter tone reads brighter, low or high", low[0] + .15 < low[1] && low[1] + .15 < low[2] && high[0] + .15 < high[1] && high[1] + .15 < high[2], low[2] - low[0]); ok("the same tone reads the same, low or high", fabs(low[1] - high[1]) < .15, low[1] - high[1]);
        /* on the scale that stays: the same three tones after a dark while and after a bright one */
        { float v[2][3]; double dn = 0, up = 0; for (int k = 0; k < 2; k++) { pn_init(a); P.per = .5f; P.dark = .1f; P.light = 2.3f; for (int r = 0; r < 15; r++) { memset(y, 0, sizeof y); vowel(y, SR / 2, r < 12 ? f0[r % 8] : 196, r < 12 ? k ? .5f : 1.8f : 1.7f - .55f * (r - 12), .1f); float b = 0; int c = 0; for (int i = 0; i + 512 <= SR / 2; i += 512) { pn_process(a, &P, y + i, L, R, 0, 512); if (i > SR / 4) b += pn_heard(a)->bright, c++; } if (r >= 12) v[k][r - 12] = b / c; } }
            for (int t = 0; t < 3; t++) dn = fmax(dn, fabs(v[0][t] - v[1][t])); up = fmin(v[0][1] - v[0][0], v[0][2] - v[0][1]); ok("on the fixed scale the same sound reads the same, whatever was before", dn < .02, dn); ok("and brighter still reads brighter", up > .08, up); P.per = P.dark = P.light = 0; }
        /* with no note at all */
        float b[2]; for (int k = 0; k < 2; k++) { memset(y, 0, sizeof y); noise(y, SR, k ? 3000 : 200, k ? 9000 : 500, .05f); for (int i = 0; i + 512 <= SR; i += 512) pn_process(a, &P, y + i, L, R, 0, 512); b[k] = pn_heard(a)->bright; } ok("noise has a brightness too", b[0] < .35f && b[1] > .7f, b[1] - b[0]); free(a); }
    return bad > 0;
}
