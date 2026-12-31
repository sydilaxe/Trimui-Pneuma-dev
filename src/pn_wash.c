/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "pn_wash.h"
#include "pn_scale.h"
#include <math.h>
#include <stddef.h>
#include <string.h>
#define SR 48000.f
#define PI2 6.2831853f
static float hann[1026];
static float rnd(unsigned *r) { *r = *r * 1664525u + 1013904223u; return (*r >> 8) / 16777216.f; }
static float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static float pole(float hz) { return 1 - expf(-PI2 * hz / SR); }
static float fall(float s, int n) { return s >= 1e6f ? 1 : expf(-6.9078f * n / (SR * s)); }      /* 60 dB in s seconds: over n samples */
void wa_clear(Wa *s, int k)
{
    if (k == WA_SUSTAIN) { for (int i = 0; i < WA_LAYERS; i++) s->sus.l[i].on = 0; s->sus.cur = -1; s->sus.since = 1 << 20; s->sus.fast = s->sus.slow = s->sus.peak = s->sus.was = 0; }
    else if (k == WA_STRINGS) { memset(&s->str, 0, sizeof s->str); }
    else if (k == WA_SMEAR) { for (int i = 0; i < WA_HEADS; i++) s->sm.h[i].on = 0; memset(s->sm.ap, 0, sizeof s->sm.ap); s->sm.have = 0; s->sm.fast = s->sm.slow = 0; s->sm.since = 0; }
    else if (k == WA_DRONE) { s->dr.l[0].on = s->dr.l[1].on = 0; s->dr.steady = 0; s->dr.env = 0; memset(s->dr.ring, 0, sizeof s->dr.ring); }
    else { s->sh.have = 0; s->sh.first = 1; s->sh.c[0] = s->sh.c[1] = (WaCut){0}; s->sh.mix = 1; }
}
void wa_init(Wa *s)
{
    memset(s, 0, sizeof *s); s->sus.rng = 11; s->sm.rng = 23; s->dr.rng = 37; s->sh.rng = 41; for (int i = 0; i < 1026; i++) hann[i] = .5f - .5f * cosf(PI2 * i / 1024); for (int k = 0; k < WA_KINDS; k++) wa_clear(s, k);
}
/* ---- a piece of sound held on: four grains of it at a time, one after another, each begun where the wave is as it would have been by now, if its note is
 * known, so that they add up to one tone and not to a crowd. age: the time since it began, in samples */
static void begin(WaLayer *l, WaGrain *g, int k, int first, long age, float octave, unsigned *rng)
{
    int room = octave > 0 ? l->len / 2 : l->len, n = (int)(room * .8f); if (n > 9600) n = 9600; if (n < 64) n = 64; g->n = n; g->at = first ? n * k / 4 : 0; int free_ = room - n; if (free_ < 0) free_ = 0;
    double at = rnd(rng) * free_; if (l->hz > 30) { const double T = SR / l->hz, t = fmod((double)(age - g->at), T), c = floor((at - t) / T) * T + t; at = c < 0 ? c + T : c; if (at > free_) at -= T; if (at < 0) at = fmod(t, T) <= free_ ? t : 0; }
    g->start = at; g->on = 1; g->pan = k & 1 ? 1 : -1;
}
static void held(WaLayer *l, float octave, float wide, float *L, float *R, int n, unsigned *rng)
{
    const float up = octave > 0 ? octave : 0, dn = octave < 0 ? -octave : 0, base = l->hz > 30 ? .5f : .82f;
    for (int k = 0; k < 4; k++) { WaGrain *g = &l->g[k]; int i = 0;
        while (i < n) { if (!g->on) begin(l, g, k, 0, l->age + i, octave, rng); int m = g->n - g->at < n - i ? g->n - g->at : n - i; const float *b = l->buf + (int)(g->start + .5), w = 1024.f / g->n, pn = .5f + .25f * wide * g->pan, gl = base * 1.4142f * cosf(1.5707963f * pn), gr = base * 1.4142f * sinf(1.5707963f * pn); const int top = l->len - (int)(g->start + .5) - 2;
            for (int j = 0; j < m; j++) { const int a = g->at + j; const float e = (a + .5f) * w; const int q = (int)e; float x = a <= top ? b[a] : 0; if (up > 0 && 2 * a <= top) x += up * b[2 * a]; if (dn > 0) x += dn * .5f * (b[a >> 1] + b[(a + 1) >> 1]); x *= hann[q] + (hann[q + 1] - hann[q]) * (e - q); L[i + j] += gl * x; R[i + j] += gr * x; }
            g->at += m; i += m; if (g->at >= g->n) g->on = 0; } }
    l->age += n;
}
static void through(float lp[2], float c, float *x, int n) { for (int j = 0; j < n; j++) { lp[0] += (x[j] - lp[0]) * c; lp[1] += (lp[0] - lp[1]) * c; x[j] = lp[1]; } }
/* ---- each note goes on. It is kept from 15 ms after it began, for as long as it lasts, half a second at most, and is heard once there are 90 ms of it */
static void sustain(WaSustain *s, const WaParams *P, const float *in, float note, int hit, int hold, float *L, float *R, int n)
{
    for (int j = 0; j < n; j++) { const float a = fabsf(in[j]); s->fast += (a - s->fast) * (a > s->fast ? .01f : .0008f); s->slow += (s->fast - s->slow) * .0003f; } s->peak = s->fast > s->peak ? s->fast : s->peak * .9995f; const int sounds = s->fast > .0025f;
    const int apart = note > 30 && s->was > 30 && fabsf(log2f(note / s->was)) > .045f; s->apart = apart ? s->apart + n : 0; if (note > 30 && !apart) s->was = note; int newer = sounds && (hit || s->fast > 2.2f * s->slow + .001f || s->apart > 960 || (s->cur < 0 && s->since > 9600)); if (s->since < 2880) newer = 0;       /* not more than one in 60 ms */
    if (newer && !hold) { int to = -1, live = 0, least = -1; if (s->cur >= 0) s->l[s->cur].rec = 0, s->l[s->cur].held = 0; s->cur = -1; s->since = 0; s->was = note; s->apart = 0; s->slow = s->fast;
        for (int i = 0; i < WA_LAYERS; i++) { WaLayer *l = &s->l[i]; if (!l->on) to = to < 0 ? i : to; else if (!l->dying) { live++; if (least < 0 || l->env < s->l[least].env) least = i; } } if (live >= (P->light ? P->light > 1 ? 3 : 5 : WA_LAYERS - 2)) s->l[least].dying = 1;
        if (to >= 0) { WaLayer *l = &s->l[to]; memset(l, 0, offsetof(WaLayer, buf)); l->on = l->rec = l->held = 1; l->born = -720; s->cur = to; } }
    s->since = s->since > 1 << 20 ? s->since : s->since + n;
    if (s->cur >= 0) { WaLayer *l = &s->l[s->cur]; if (s->fast < .3f * s->peak && s->fast < .5f * s->slow) l->held = 0; if (!sounds) l->held = 0; if (l->held && note > 30 && l->hz <= 0 && l->len > 1440) l->hz = note;
        if (l->rec) { for (int j = 0; j < n && l->len < WA_SEG; j++) if (l->born++ >= 0) l->buf[l->len++] = in[j]; if (l->len >= WA_SEG || !l->held) l->rec = 0; } if (!l->held && !hold) { s->cur = -1; s->peak = s->fast; if (l->len < 1200) l->on = 0; } }
    const float rise = P->bloom > .002f ? 1 - expf(-3.f * n / (SR * P->bloom)) : 1, down = fall(P->length, n);
    for (int i = 0; i < WA_LAYERS; i++) { WaLayer *l = &s->l[i]; if (!l->on || (l->rec && l->len < 4320)) continue; if (!l->g[0].n) { for (int k = 0; k < 4; k++) begin(l, &l->g[k], k, 1, l->age, P->octave, &s->rng); l->pan = (rnd(&s->rng) - .5f) * .7f; }
        float e0 = l->env; if (l->dying) l->env *= .9f; else if (l->held && l->turn < .5f) { l->env += (1 - l->env) * rise; } else if (!hold) { if (l->turn < .97f && l->env < .9f && l->born < P->bloom * SR) l->env += (1 - l->env) * rise; else l->turn = 1, l->env *= down; }
        l->born += l->rec ? 0 : n; if (l->env < 3e-4f && (l->dying || l->turn >= 1)) { l->on = 0; continue; }
        float a[64] = {0}, b[64] = {0}; held(l, P->octave, P->wide, a, b, n, &s->rng); const float fc = 14000 * powf(2, -P->dark * 6.5f * (l->env > 1e-4f && l->turn >= 1 ? clampf(-log10f(l->env) / 2, 0, 1) : 0) - P->dark * .6f), c = pole(fc < 150 ? 150 : fc); through(l->lp[0], c, a, n); through(l->lp[1], c, b, n);
        const float p = l->pan * P->wide, gl = .85f * (1 - (p > 0 ? p : 0)), gr = .85f * (1 + (p < 0 ? p : 0)), d = (l->env - e0) / n; for (int j = 0; j < n; j++) { const float e = e0 + d * (j + 1); L[j] += a[j] * e * gl; R[j] += b[j] * e * gr; } }
}
/* ---- the last note that was held, for good, until another is held as long */
static void drone(WaDrone *s, const WaParams *P, const float *in, float note, int hold, float *L, float *R, int n)
{
    for (int j = 0; j < n; j++) { s->ring[s->w++ & 32767] = in[j]; const float a = fabsf(in[j]); s->env += (a - s->env) * (a > s->env ? .004f : .0004f); }
    if (s->env < .003f || hold) s->steady = s->taken = 0, s->hz = 0, s->x = s->env; else { if (note > 30 && s->hz > 30 && fabsf(log2f(note / s->hz)) > .04f) s->steady = s->taken = 0, s->hz = note; else if (note > 30) s->hz = s->hz > 30 ? s->hz + (note - s->hz) * .02f : note; if (s->env > 2.5f * s->x + .002f || s->env < .3f * s->x) s->steady = s->taken = 0, s->x = s->env; s->x += (s->env - s->x) * .004f; s->steady += n; }
    const int need = (int)(SR * (P->catch_ < .08f ? .08f : P->catch_)); WaLayer *l = &s->l[s->cur];
    if (s->steady >= need && !(l->on && l->hz > 30 && s->hz > 30 && fabsf(log2f(s->hz / l->hz)) < .02f) && !s->taken && !s->l[!s->cur].on) {
        s->cur = !s->cur; l = &s->l[s->cur]; memset(l, 0, offsetof(WaLayer, buf)); l->on = 1; l->hz = s->hz; l->len = need * 9 / 10 < WA_SEG ? need * 9 / 10 : WA_SEG; float e = 1e-9f; for (int i = 0; i < l->len; i++) { l->buf[i] = s->ring[(s->w - l->len + i) & 32767]; e += l->buf[i] * l->buf[i]; } e = .11f / sqrtf(e / l->len + 1e-6f); if (e > 6) e = 6; for (int i = 0; i < l->len; i++) l->buf[i] *= e;       /* an even level: a drone isn't played louder and softer */
        for (int k = 0; k < 4; k++) begin(l, &l->g[k], k, 1, l->age, P->octave, &s->rng); s->taken = 1; }       /* once for each time it is held */
    const float t = P->bloom < .03f ? .03f : P->bloom, step = n / (SR * t); s->lfo[0] += n * .061f / SR; s->lfo[1] += n * .097f / SR; for (int q = 0; q < 2; q++) if (s->lfo[q] >= 1) s->lfo[q] -= 1;
    for (int i = 0; i < 2; i++) { l = &s->l[i]; if (!l->on) continue; float e0 = l->env; l->env = clampf(l->env + (i == s->cur ? step : -step), 0, 1); if (i != s->cur && l->env <= 0) { l->on = 0; continue; }
        float a[64] = {0}, b[64] = {0}; held(l, P->octave, P->wide, a, b, n, &s->rng); const float v = P->sway, m0 = sinf(PI2 * s->lfo[0]), m1 = sinf(PI2 * s->lfo[1]), c0 = pole(14000 * powf(2, -5.5f * P->dark - 1.6f * v * (.5f + .5f * m0))), c1 = pole(14000 * powf(2, -5.5f * P->dark - 1.6f * v * (.5f + .5f * m1))); through(l->lp[0], c0, a, n); through(l->lp[1], c1, b, n);
        const float s0 = sinf(1.5707963f * e0), s1 = sinf(1.5707963f * l->env), gl = 1 - .35f * v * (.5f + .5f * m1), gr = 1 - .35f * v * (.5f - .5f * m1); for (int j = 0; j < n; j++) { const float e = s0 + (s1 - s0) * (j + 1) / n; L[j] += a[j] * e * gl; R[j] += b[j] * e * gr; } }
}
/* ---- time slowed: from each start a head goes through what was played, many times slower, and long grains are taken from round where it is */
static void smear(WaSmear *s, const WaParams *P, const float *in, int hit, int hold, float *L, float *R, int n)
{
    if (!hold) for (int j = 0; j < n; j++) { s->ring[s->w++ & (WA_RING - 1)] = in[j]; const float a = fabsf(in[j]); s->fast += (a - s->fast) * (a > s->fast ? .01f : .0008f); s->slow += (s->fast - s->slow) * .0003f; } if (s->have < WA_RING) s->have += n; s->since += n;
    const int every = (int)(SR * clampf(P->length / 3, .4f, 3)); int none = 1; for (int i = 0; i < WA_HEADS; i++) none &= !s->h[i].on; if (!hold && s->fast > .0025f && ((none && s->have > 480) || (s->since > 4800 && (hit || s->fast > 2.2f * s->slow + .001f || s->since > every)))) { s->since = 0; int to = -1, live = 0, old = -1; for (int i = 0; i < WA_HEADS; i++) if (!s->h[i].on) to = i; else if (!s->h[i].dying) { live++; if (old < 0 || s->h[i].age > s->h[old].age) old = i; } if (live >= (P->light ? P->light > 1 ? 2 : 3 : WA_HEADS - 2)) s->h[old].dying = 1;
        if (to >= 0) { memset(&s->h[to], 0, sizeof s->h[to]); s->h[to].on = 1; s->h[to].from = s->w - (s->have > 960 ? 960 : 0); } }
    const float down = fall(P->length, n), size = SR * .05f * powf(16, P->blur); float a[64] = {0}, b[64] = {0};
    for (int i = 0; i < WA_HEADS; i++) if (s->h[i].on) { const float e0 = s->h[i].env; float x[64] = {0}, y[64] = {0}; const int there = (int)(s->w - s->h[i].from); s->h[i].age += hold ? 0 : n; if (there < 2400) continue;
        if (s->h[i].dying) s->h[i].env *= .97f; else if (s->h[i].age < 7200) s->h[i].env += (1 - s->h[i].env) * .02f; else if (!hold) s->h[i].env *= down; if (s->h[i].env < 3e-4f && s->h[i].age > 7200) { s->h[i].on = 0; continue; }
        s->h[i].pos += n / (P->slow < 1 ? 1 : P->slow);
        for (int k = 0; k < WA_GRAINS; k++) { WaGrain *g = &s->h[i].g[k]; int j = 0; while (j < n) { if (!g->on) { int z = (int)(size * (.7f + .6f * rnd(&s->rng))), room = there; if (z > room * 9 / 10) z = room * 9 / 10; float at = (float)s->h[i].pos + (rnd(&s->rng) - .5f) * z * (.3f + P->blur); if (at > room - z - 8) at = room - z - 8; if (at < 0) at = 0; g->start = at; g->pan = (rnd(&s->rng) - .5f) * P->wide; g->at = g->n ? 0 : z * k / WA_GRAINS; g->n = z; g->on = 1; }
                const int m = g->n - g->at < n - j ? g->n - g->at : n - j; const unsigned p = s->h[i].from + (unsigned)g->start + g->at; const float w = 1024.f / g->n, gl = .95f * cosf(1.5707963f * (.5f + g->pan)), gr = .95f * sinf(1.5707963f * (.5f + g->pan)); for (int q = 0; q < m; q++) { const float e = (g->at + q + .5f) * w; const int u = (int)e; const float v = s->ring[(p + q) & (WA_RING - 1)] * (hann[u] + (hann[u + 1] - hann[u]) * (e - u)); x[j + q] += gl * v; y[j + q] += gr * v; }
                g->at += m; j += m; if (g->at >= g->n) g->on = 0; } }
        const float fc = 14000 * powf(2, -P->dark * (1 + 5.5f * clampf(-log10f(s->h[i].env + 1e-4f) / 2, 0, 1))), c = pole(fc < 150 ? 150 : fc); through(s->h[i].lp[0], c, x, n); through(s->h[i].lp[1], c, y, n); const float d = (s->h[i].env - e0) / n; for (int j = 0; j < n; j++) { const float e = e0 + d * (j + 1); a[j] += x[j] * e; b[j] += y[j] * e; } }
    /* and what is left of the edges is spread */
    static const int len[2][4] = {{241, 613, 1361, 2341}, {277, 569, 1423, 2251}}; const float g = .62f * (P->blur > .5f ? 1 : 2 * P->blur); int w = s->apw; for (int c = 0; c < 2; c++) { float *x = c ? b : a; for (int k = 0; k < 4; k++) { float *d = s->ap[c][k]; const int N = len[c][k]; int q = w % N; for (int j = 0; j < n; j++) { const float o = d[q], v = x[j] + g * o; d[q] = v; x[j] = o - g * v; if (++q >= N) q = 0; } } } s->apw += n; if (s->apw > 1 << 28) s->apw = 0;
    for (int j = 0; j < n; j++) L[j] += a[j], R[j] += b[j];
}
/* ---- strings beside the player: each rings with what it is near */
static void tune(WaStrings *s, const WaParams *P, float note)
{
    int c = 0; const int from = 12 * (P->low + 1) + P->key; float f[WA_STRINGS_N];
    if (P->tuned == WT_HEARD) { if (note > 50 && note < 2400) { int m = (int)lrintf(69 + 12 * log2f(note / 440)), at = -1; for (int i = 0; i < 8; i++) if (s->last[i] == m) at = i; if (at < 0) s->last[s->next++ & 7] = m; } for (int o = 0; o < 3; o++) for (int i = 0; i < 8; i++) f[c++] = s->last[i] > 0 ? 440 * powf(2, (s->last[i] + 12 * (o - 1) - 69) / 12) : 0; }
    else for (int m = from; c < WA_STRINGS_N; m++) { const int k = ((m - P->key) % 12 + 12) % 12; if (m > 100) { f[c++] = 0; continue; } if (P->tuned == WT_FIFTHS ? k == 0 || k == 7 : P->tuned == WT_ALL || !P->scale || ps_snap(P->scale, P->key, m) == m) f[c++] = 440 * powf(2, (m - 69) / 12.f); }
    for (int i = 0; i < WA_STRINGS_N; i++) if (f[i] != s->hz[i]) { s->hz[i] = f[i]; if (f[i] <= 0) memset(s->d[i], 0, sizeof s->d[i]); }
}
static void strings(WaStrings *s, const WaParams *P, const float *in, float note, int hold, float *L, float *R, int n)
{
    tune(s, P, note); const float d = .02f + .48f * P->dark * P->dark; float x[64]; for (int j = 0; j < n; j++) { s->hp += (in[j] - s->hp) * .006f; x[j] = hold ? 0 : in[j] - s->hp; }
    for (int i = 0; i < WA_STRINGS_N; i++) { float hz = s->hz[i]; if (hz < 48 || hz > 5000) continue; float D = SR / hz - d - .5f; int N = (int)D; float fr = D - N + .5f; if (fr < .3f) fr += 1, N--; if (N > 1020 || N < 2) continue; const float a = (1 - fr) / (1 + fr), T = P->length * powf(220 / hz, .35f), g = hold ? 1 : fall(T, (int)(SR / hz)), ex = .4f * powf(1 - (g > .99999f ? .99999f : g), .72f), pn = .5f + .42f * P->wide * (i & 1 ? 1 : -1) * (i + 2.f) / (WA_STRINGS_N + 2), gl = cosf(1.5707963f * pn), gr = sinf(1.5707963f * pn), bz = P->buzz * P->buzz * 14; float *b = s->d[i], z = s->z[i], ap = s->ap[i], dc = s->dc[i]; int w = s->at;
        for (int j = 0; j < n; j++, w++) { const float v = b[(w - N) & 1023], u = b[(w - N - 1) & 1023]; const float y = a * v + u - a * ap; ap = y; const float o = (1 - d) * y + d * z; z = y; b[w & 1023] = g * o + ex * x[j] + 1e-18f; float q = o; if (bz > 0) { float k = bz * o * o; k = k / (1 + k) * (.25f + fabsf(o)); dc += (k - dc) * .003f; q += 1.5f * (k - dc) * (o > 0 ? 1 : .3f); } L[j] += gl * q; R[j] += gr * q; }
        s->z[i] = z; s->ap[i] = ap; s->dc[i] = dc; }
    s->at = (s->at + n) & 1023;
}
/* ---- cut up: at each step of the beat it is decided what the next one is made of: what comes in, or the last step again, backwards, in small pieces, an octave away, or an earlier one */
static float cut(const WaShred *s, WaCut *c, float live)
{
    if (!c->kind) { c->at++; return live; } const int piece = c->len, at = c->at++; const float t = at * c->rate; const int whole = c->kind < 0 ? (int)(piece - 2 - t) : (int)t; const float fr = c->kind < 0 ? 0 : t - whole; if (whole < 0 || whole > piece * 2) return 0; const unsigned p = c->from + whole; float y = s->ring[p & (WA_CUTS - 1)]; if (fr > 0) y += (s->ring[(p + 1) & (WA_CUTS - 1)] - y) * fr; return y;
}
static void shred(WaShred *s, const WaParams *P, const float *in, int hold, float wide, float *L, float *R, int n)
{
    const float unit = P->inc > 1e-9 ? (float)(1 / P->inc) : 24000; const int len = (int)clampf(unit, 480, 384000);
    for (int j = 0; j < n; j++) {
        if (!hold) s->ring[s->w & (WA_CUTS - 1)] = in[j], s->w++, s->have += s->have < WA_CUTS - 8;
        const double q = P->pos + P->inc * j; const long long k = (long long)floor(q); WaCut *c = &s->c[0];
        if ((k != s->step && !(k == s->step - 1 && q - k > .8)) || s->first) { s->first = 0; s->step = k; s->c[1] = s->c[0]; s->mix = 0; c = &s->c[0]; const float at = (float)(q - k); *c = (WaCut){0}; c->gate = len; c->at = (int)(at * len); s->side = 0;
            if (rnd(&s->rng) < P->chance && s->have > len + 64) { int bits = 0; if (rnd(&s->rng) < P->again) bits = 1 + (int)(rnd(&s->rng) * 2.99f); int piece = len >> bits; if (piece < 720) piece = 720; int back = 1 + (int)(rnd(&s->rng) * rnd(&s->rng) * 4); while (back > 1 && s->have < len * (back + 1)) back--;
                c->rate = 1; if (rnd(&s->rng) < P->jump) c->rate = rnd(&s->rng) < .5f ? .5f : 2; if (c->rate > 1 && s->have < 2 * len * back + 64) c->rate = 1; c->kind = rnd(&s->rng) < P->back ? -1 : 1; if (c->kind < 0) c->rate = 1; c->len = piece; c->from = s->w - (unsigned)(len * back * (c->rate > 1 ? 2 : 1)); s->side = (rnd(&s->rng) - .5f) * wide; }
            c->gate = (int)(len * (c->kind ? P->gate : 1)); }
        const int at = c->at, piece = c->kind ? c->len : len; const int in_ = c->kind ? at % (piece ? piece : 1) : at; float y; if (c->kind) { WaCut t = *c; t.at = in_; y = cut(s, &t, in[j]); c->at++; const int e = in_ < piece - 1 - in_ ? in_ : piece - 1 - in_; if (e < 96) y *= (e + 1) / 97.f; const int left = c->gate - at; y *= left <= 0 ? 0 : left < 240 ? left / 240.f : 1; } else y = cut(s, c, in[j]);
        if (s->mix < 1) { WaCut *o = &s->c[1]; float v = 0; if (o->kind) { WaCut t = *o; t.at = o->len ? o->at % o->len : 0; v = o->at < o->gate ? cut(s, &t, in[j]) : 0; o->at++; } else v = in[j]; y = y * s->mix + v * (1 - s->mix); s->mix += 1 / 192.f; }
        L[j] += y * (s->side > 0 ? 1 - s->side : 1); R[j] += y * (s->side < 0 ? 1 + s->side : 1); }
}
void wa_process(Wa *s, int kind, const WaParams *P, float level, const float *in, float note, int hit, int hold, float *l, float *r, int n)
{
    const float v0 = s->level[kind]; if (level <= 0 && v0 <= 1e-4f) { s->level[kind] = 0; return; } if (v0 <= 0) wa_clear(s, kind); float v1 = v0 + (level - v0) * .2f, a[64] = {0}, b[64] = {0};
    if (kind == WA_SUSTAIN) sustain(&s->sus, P, in, note, hit, hold, a, b, n); else if (kind == WA_STRINGS) strings(&s->str, P, in, note, hold, a, b, n); else if (kind == WA_SMEAR) smear(&s->sm, P, in, hit, hold, a, b, n); else if (kind == WA_DRONE) drone(&s->dr, P, in, note, hold, a, b, n); else shred(&s->sh, P, in, hold, P->wide, a, b, n);
    for (int j = 0; j < n; j++) { const float v = v0 + (v1 - v0) * (j + 1) / n; l[j] += a[j] * v; r[j] += b[j] * v; } s->level[kind] = v1;
}
