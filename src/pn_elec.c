/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "pn_elec.h"
#include "pn_os.h"
#include <stdint.h>
#include <string.h>
#define SR 48000.f
const char *const px_names[PX_KINDS] = {"LIVE WIRE", "SWARM", "MAGNETS", "AURORA", "PULSAR", "SHORTWAVE"};
const char *const px_color[PX_KINDS] = {"Feedback", "Scatter", "Magnetism", "Shimmer", "Blur", "Static"}, *const px_motion[PX_KINDS] = {"Arcing", "Wander", "Unrest", "Drift", "Pulse speed", "Mistuning"};
static inline float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static inline float rnd(Px *s) { s->rng = s->rng * 1664525u + 1013904223u; return (float)(int32_t)s->rng / 2147483648.f; }
static inline float sine(float p) { p -= floorf(p + .5f); float y = p * (8 - 16 * fabsf(p)); return y * (.775f + .225f * fabsf(y)); }       /* p in turns */
static inline float blep(float p, float d) { if (p < d) { p /= d; return p + p - p * p - 1; } if (p > 1 - d) { p = (p - 1) / d; return p * p + p + p + 1; } return 0; }
static inline float saw(float *p, float d) { *p += d; if (*p >= 1) *p -= 1; return 2 * *p - 1 - blep(*p, d); }
float px_tail(float x) { return .02f * powf(400, x); }
void px_init(Px *s) { memset(s, 0, sizeof *s); s->rng = 91; for (int v = 0; v < PX_VOICES; v++) for (int i = 0; i < PX_P; i++) s->v[v].ph[i] = .5f + .5f * rnd(s), s->v[v].r[i] = rnd(s); }

/* each note has an overloaded amplifier of its own. Softly blown the contact is bad and it arcs; hard, the loudspeaker comes back into the input at a harmonic */
static void wire(Px *s, const PxParams *P, const PxNote *N, float *L, float *R, int n)
{
    for (int v = 0; v < PX_VOICES; v++) { PxAmp *A = &s->amp[v]; float e = s->v[v].e, b = clampf(s->v[v].b, 0, 1); if (e < 1e-5f) { if (A->hp != 0) memset(A, 0, sizeof *A); continue; }
        float drive = 1.6f + 26 * P->dirt * P->dirt + 7 * b, back = P->color * clampf(1.5f * b - .25f, 0, 1) * .95f, len = clampf(1 / clampf(s->v[v].f[0], 1e-4f, .2f) / (b > .8f ? 3 : 2) - 6, 4, 1020), lc = 1 - expf(-6.2831853f * (700 + 3500 * N[v].tone + 3500 * b) / SR), d = clampf(s->v[v].f[0], 1e-4f, .2f), pan = .5f + .16f * ((v * 3 % 8) / 3.5f - 1), wd = .5f - .38f * b, go = e * .95f;
        for (int j = 0; j < n; j++) {
            float y = saw(&s->v[v].ph[0], d), q = s->v[v].ph[0] + wd; if (q >= 1) q -= 1; y = .55f * y + .45f * (y - (2 * q - 1 - blep(q, d)));
            if (--s->v[v].n <= 0) { float bad = P->motion * (1 - clampf(1.3f * b, 0, 1)); s->v[v].gate = rnd(s) * .5f + .5f < .75f * bad ? .12f * (rnd(s) + 1) : 1; s->v[v].n = 40 + (int)((rnd(s) + 1) * (s->v[v].gate < 1 ? 250 : 1400)); }      /* an arc: broken off, for a few ms at a time */
            s->v[v].amp += (s->v[v].gate - s->v[v].amp) * .12f; y *= s->v[v].amp * (1 + P->air * .4f * rnd(s));
            int i = (int)len; float f = len - i, a = A->line[(A->w - i) & 1023], c = A->line[(A->w - i - 1) & 1023], t[2]; y = drive * .22f * y + back * (a + (c - a) * f) * 1.6f + .1f;
            twice(A->up, y, t); t[0] = mean_tanh(A->sat, t[0]); t[1] = mean_tanh(A->sat, t[1]); y = half(A->down, t);
            A->hp += (y - A->hp) * .011f; y -= A->hp; A->line[A->w = (A->w + 1) & 1023] = y; A->cab[0] += (y - A->cab[0]) * lc; A->cab[1] += (A->cab[0] - A->cab[1]) * lc; A->cab[2] += (y - A->cab[2]) * .2f;
            y = (A->cab[1] + .35f * (A->cab[1] - A->cab[2]) * N[v].tone) * go; L[j] += y * 2 * (1 - pan); R[j] += y * 2 * pan; } }
}
/* seven oscillators to a note, each wandering on its own. Breath calls them together: soft, a cloud around the note; full, one wide unison */
static void swarm(Px *s, const PxParams *P, const PxNote *N, float *L, float *R, int n)
{
    for (int v = 0; v < PX_VOICES; v++) { if (s->v[v].e < 1e-5f) continue;
        float b = clampf(s->v[v].b, 0, 1), far_ = P->color * (9 * (1 - b) * (1 - b) * (1 - b) + .16f) + .03f, wr = (.0004f + .012f * P->motion * P->motion) * n / 16, d[7], c = clampf(250 * powf(2, 3.2f * N[v].tone + 3.2f * b) * sqrtf(N[v].hz / 220), 80, 15000), g = 1 - expf(-6.2831853f * c / SR), e = s->v[v].e * .3f, dr = 1 + 5 * P->dirt;
        for (int i = 0; i < 7; i++) { float *r = &s->v[v].r[i]; *r += rnd(s) * sqrtf(wr) - *r * wr * .5f; *r = clampf(*r, -1.6f, 1.6f); d[i] = clampf(s->v[v].f[0] * exp2f(far_ * (i ? *r : .05f * *r) / 12), 1e-4f, .2f); }
        float *z = s->v[v].lp; for (int j = 0; j < n; j++) { float l = 0, r = 0; for (int i = 0; i < 7; i++) { float y = saw(&s->v[v].ph[i], d[i]), p = i * (1 / 6.f); l += y * (1 - .8f * p); r += y * (.2f + .8f * p); }
            if (P->dirt > 0) { l = l * dr; l = l / (1 + .35f * fabsf(l)) * 1.15f; r = r * dr; r = r / (1 + .35f * fabsf(r)) * 1.15f; } float w = P->air * .5f * rnd(s); z[0] += (l + w - z[0]) * g; z[1] += (z[0] - z[1]) * g; z[2] += (r - w - z[2]) * g; z[3] += (z[2] - z[3]) * g; L[j] += z[1] * e; R[j] += z[3] * e; } }
}
/* a note and three companions, near a fifth, an octave and a twelfth of it but never quite. Breath is the magnet: soft, they drift and chatter; as it grows it pulls
 * them in step with the note, one after another, and at the full they are locked */
static void magnets(Px *s, const PxParams *P, const PxNote *N, float *L, float *R, int n)
{
    static const float ratio[4] = {1, 1.5f, 2, 3};
    for (int v = 0; v < PX_VOICES; v++) { float e = s->v[v].e, b = clampf(s->v[v].b, 0, 1); if (e < 1e-5f) continue; float *ph = s->v[v].ph, f = s->v[v].f[0], pull = P->color * 2 * b * b * .12f, back = P->color * (1 - b) * .9f, g = e * .5f, own = (.05f + .5f * N[v].tone + .8f * b) * .32f, w = 1 + 4 * P->dirt * (.3f + b), pan = .3f * ((v * 3 % 8) / 3.5f - 1); float df[4], am[4];
        for (int i = 1; i < 4; i++) { float *r = &s->v[v].r[i]; *r = clampf(*r + rnd(s) * .03f * n / 16 - *r * .0004f, -1, 1); df[i] = f * ratio[i] * (1 + (.004f + .05f * P->motion) * (*r + (i & 1 ? .4f : -.5f))); am[i] = (i == 2 ? .5f : .38f) * (.35f + .65f * b); }
        for (int j = 0; j < n; j++) { float push = 0, l = 0, r = 0;
            for (int i = 1; i < 4; i++) { float x = sine(ratio[i] * ph[0] - ph[i]); push -= x; ph[i] += df[i] + f * ratio[i] * pull * 4 * x; float y = sine(ph[i]) * am[i]; if (i & 1) l += y; else r += y; if (i == 3) l += .3f * y, r += .7f * y; }       /* theirs to the note; and a little of the note's to them, which is the chatter */
            ph[0] += f * (1 + .30f * back * push); if (ph[0] >= 2) { ph[0] -= 2; ph[1] -= 3; ph[2] -= 4; ph[3] -= 6; }
            float y = sine(ph[0] + own * s->v[v].lp[0]); s->v[v].lp[0] += (y - s->v[v].lp[0]) * .5f; float air = P->air * .3f * rnd(s) * b; l = y + l + air; r = y + r - air; if (P->dirt > 0) l = sine(.2f * w * l) / (.5f + .5f * w) * 1.8f, r = sine(.2f * w * r) / (.5f + .5f * w) * 1.8f;
            L[j] += l * g * (1 - pan); R[j] += r * g * (1 + pan); }
        for (int i = 1; i < 4; i++) if (fabsf(ph[i] - ratio[i] * ph[0]) > 4) ph[i] -= rintf(ph[i] - ratio[i] * ph[0]); }
}
/* a note's harmonics lie folded together around it, a glowing cluster; breath opens them out, slowly, into the whole series, and each swells in its own time */
static void aurora(Px *s, const PxParams *P, const PxNote *N, float *L, float *R, int n)
{
    static const float num[PX_P] = {1, 2, 3, 4, 5, 6, 8, 9, 12, 16}; float slow = .05f * powf(60, P->motion), k = 1 - expf(-n / (SR * slow * .4f)), aq = 1 - expf(-n / (SR * (.02f + .12f * P->motion)));
    for (int v = 0; v < PX_VOICES; v++) {
        float e = s->v[v].e, b = clampf(s->v[v].b, 0, 1); if (e < 1e-5f) continue; if (N[v].fresh && e < .003f) for (int i = 0; i < PX_P; i++) s->v[v].f[i] = 0, s->v[v].a[i] = 0;
        float open = clampf(1.35f * b, 0, 1), tilt = 1.9f - 1.1f * N[v].tone - .75f * b; open = .12f + .88f * open * open * (3 - 2 * open);
        for (int i = 0; i < PX_P; i++) { float to = powf(num[i], open) * (1 + .0025f * P->dirt * (i * 7 % 5 - 2) * i), *q = &s->v[v].f[i], *r = &s->v[v].r[i]; if (*q <= 0) *q = 1; *q *= powf(to / *q, k); float f = N[v].hz * *q; *r += (.03f + .5f * (i * 5 % 7) / 7) * (.25f + P->motion) * n / SR; if (*r > 1) *r -= 2;
            float up = num[i] >= 8 ? P->color * 2.6f : 1, want = up * powf(num[i], -tilt) * (.55f + .45f * sine(*r * .5f)) * e * (f < 16000 ? 1 : 0), a0 = s->v[v].a[i], da = (want - a0) * aq / n, d = f / SR, ph = s->v[v].ph[i], pan = .5f + .42f * ((i * 3 + v) % 7 / 3.f - 1);
            for (int j = 0; j < n; j++) { ph += d; float y = sine(ph) * a0 * .5f; a0 += da; L[j] += y * (1 - pan) * 1.5f; R[j] += y * pan * 1.5f; } s->v[v].ph[i] = ph - floorf(ph); s->v[v].a[i] = a0; }
        if (P->air > 0) { float g = clampf(N[v].hz * 3 / SR * 6.28f, .01f, .8f), en = e * P->air * .35f, *z = s->v[v].lp; for (int j = 0; j < n; j++) { float w = rnd(s); z[0] += (w - z[0]) * g; z[1] += (z[0] - z[1]) * g * .3f; float y = (z[0] - z[1]) * en; L[j] += y; R[j] -= y * .6f; } } }
}
/* each note beats at its own pitch, so many octaves down: two notes a fifth apart beat three against two. Harder breath beats twice, four, eight times as fast */
static void pulsar(Px *s, const PxParams *P, const PxNote *N, float *L, float *R, int n)
{
    float low = 1.1f * powf(2, 3 * P->motion); for (int v = 0; v < PX_VOICES; v++) { if (s->v[v].e < 1e-5f) continue; float *ph = s->v[v].ph, b = s->v[v].b, d = s->v[v].f[0];
        float hold = P->color * P->color, idx = (.1f + 1.4f * N[v].tone * N[v].tone + 1.6f * b) * .16f, noise = P->air * .7f;
        if (N[v].fresh) ph[1] = 1;     /* a note begins on a beat */
        float rate = N[v].hz; while (rate > 2 * low) rate *= .5f; int fast = b > .85f ? 8 : b > .6f ? 4 : b > .32f ? 2 : 1; float beat = rate * fast / SR, fall = expf(-1 / (SR * (.012f + .16f / (rate * fast) + .9f * hold / rate)));
        for (int j = 0; j < n; j++) { ph[1] += beat; if (ph[1] >= 1) { ph[1] -= floorf(ph[1]); s->v[v].gate = 1; s->v[v].side = -s->v[v].side; if (s->v[v].side == 0) s->v[v].side = v & 1 ? 1 : -1; }
            s->v[v].gate *= fall; s->v[v].amp += ((s->v[v].gate > hold * .75f ? s->v[v].gate : hold * .75f) - s->v[v].amp) * .02f; ph[0] += d; if (ph[0] >= 1) ph[0] -= 1; ph[2] += d * 2.0009f; if (ph[2] >= 1) ph[2] -= 1; float g = s->v[v].amp, y = sine(ph[0] + idx * (.3f + g) * sine(ph[2] + .1f * s->v[v].lp[0]));
            if (P->dirt > 0) { float w = 1 + 6 * P->dirt * g; y = sine(.25f * w * y); } y += noise * g * g * rnd(s); s->v[v].lp[0] = y; y *= g * s->v[v].e * .8f; s->v[v].r[1] += (s->v[v].side * .38f - s->v[v].r[1]) * .004f; L[j] += y * (.5f - s->v[v].r[1]) * 1.3f; R[j] += y * (.5f + s->v[v].r[1]) * 1.3f; } }
}
/* every note a station. Softly blown it is off the frequency: all its harmonics shifted by as many Hz, a whistle, static, fading. Full breath tunes it in */
static void shortwave(Px *s, const PxParams *P, const PxNote *N, float *L, float *R, int n)
{
    float bl[16] = {0}, br[16] = {0}, all = 0; for (int v = 0; v < PX_VOICES; v++) { float e = s->v[v].e; if (e < 1e-5f) continue; float b = clampf(s->v[v].b, 0, 1), off = (1 - b) * (1 - b) * (1 - b) * (1 - b), dr = 1 + 5 * P->dirt, vl[16] = {0}, fade = .95f * clampf(1.4f * (1 - b), 0, 1); all += e * (.3f + .7f * (1 - b)); s->v[v].r[0] += rnd(s) * .02f - s->v[v].r[0] * .0006f; s->v[v].r[1] += n / SR * (.11f + .05f * v); s->v[v].r[1] -= floorf(s->v[v].r[1]);
        float shift = P->motion * P->motion * off * 1200 * (.6f + clampf(s->v[v].r[0], -.6f, .6f)) * (v & 1 ? -1 : 1), hz = N[v].hz > 0 ? s->v[v].f[0] * SR : 220, pan = .5f + .3f * ((v * 5 % 8) / 3.5f - 1), tl = 1.6f - 1.1f * N[v].tone;
        for (int i = 0; i < 8; i++) { float f = hz * (i + 1) + shift, a = powf(i + 1, -tl) * (1 - fade * (.5f + .5f * sine(s->v[v].r[1] + .13f * i))) * e * .55f, a0 = s->v[v].a[i], da, ph = s->v[v].ph[i], d = f / SR; if (fabsf(f) > 9000) a = 0; da = (a - a0) * .2f / n; for (int j = 0; j < n; j++) { ph += d; vl[j] += sine(ph) * a0; a0 += da; } s->v[v].ph[i] = ph - floorf(ph); s->v[v].a[i] = a0; }
        float w = P->motion * off * e * .22f, d = (fabsf(shift) * 2.2f + 120) / SR, ph = s->v[v].ph[8]; for (int j = 0; j < n; j++) { float x = vl[j] * dr; x = x / (1 + .6f * P->dirt * fabsf(x)) / (1 + 1.5f * P->dirt); bl[j] += x * (1 - pan); br[j] += x * pan; ph += d; float y = sine(ph) * w; bl[j] += y * pan; br[j] += y * (1 - pan); } s->v[v].ph[8] = ph - floorf(ph); }
    float st = (P->color * .8f + P->air * .3f) * clampf(all, 0, 1.2f); for (int j = 0; j < n; j++) { float w = rnd(s), *z = s->noise; if (rnd(s) > .99985f - .0008f * P->color) z[2] = (rnd(s) > 0 ? 3 : -3) * P->color; z[2] *= .93f; z[0] += (w - z[0]) * .32f; z[1] += (z[0] - z[1]) * .06f; float q = ((z[0] - z[1]) * .9f + z[2] * .35f) * st;
        float l = bl[j] + q, r = br[j] + q * .8f; float *c = s->cab; c[0] += (l - c[0]) * .45f; c[1] += (r - c[1]) * .45f; c[2] += (c[0] - c[2]) * .018f; c[3] += (c[1] - c[3]) * .018f; const float g = 1.5f; L[j] += (c[0] - c[2]) * g; R[j] += (c[1] - c[3]) * g; }
}
/* a valve that all the notes share, stirred in only as far as a second note is blown: sums and differences of what is played, under the notes and not over them */
static void rub(Px *s, const PxParams *P, float *l, float *r, int n)
{
    float a = 0, b = 0; for (int v = 0; v < PX_VOICES; v++) { float e = s->v[v].e; if (e > a) b = a, a = e; else if (e > b) b = e; } float to = P->rub * clampf(1.6f * b - .1f, 0, 1), from = s->rub, d; s->rub += (to - s->rub) * (1 - expf(-n / (SR * .05f))); if (s->rub < 1e-4f && from < 1e-4f) return; d = (s->rub - from) / n;
    const float g = 2.2f + 5 * P->rub * b, bias = .35f, base = tanhf(bias);
    for (int j = 0; j < n; j++) { float x = .5f * (l[j] + r[j]), t[2]; s->rl += (x - s->rl) * .28f; twice(s->rup, s->rl * g + bias, t); t[0] = mean_tanh(s->rsat, t[0]); t[1] = mean_tanh(s->rsat, t[1]); float y = half(s->rdn, t) - base; s->rh += (y - s->rh) * .004f; y -= s->rh; s->rb += (y - s->rb) * .35f; from += d; y = s->rb * .5f; l[j] += from * (y - .55f * l[j]); r[j] += from * (y - .55f * r[j]); }
}
void px_process(Px *s, const PxParams *P, const PxNote *N, float *L, float *R, int n)
{
    if (P->kind != s->was) { px_init(s); s->was = P->kind; } float rise = 1 - expf(-n / (SR * .006f)), fall = 1 - expf(-n / (SR * px_tail(P->tail))), quick = 1 - expf(-n / (SR * .012f));
    /* breath twice over: how loud, which rings on for as long as the tail; and how it sounds, which follows at once */
    for (int v = 0; v < PX_VOICES; v++) { float to = N[v].on ? N[v].breath : 0, *e = &s->v[v].e; *e += (sqrtf(to) * .75f + to * .25f - *e) * (to > *e ? rise : fall); if (!N[v].on && *e < 2e-4f) *e = 0; s->v[v].b += ((N[v].on ? to : s->v[v].b * .999f) - s->v[v].b) * quick; if (P->kind != PX_AURORA) s->v[v].f[0] = N[v].hz / SR; }
    static void (*const play[PX_KINDS])(Px *, const PxParams *, const PxNote *, float *, float *, int) = {wire, swarm, magnets, aurora, pulsar, shortwave}; float l[16] = {0}, r[16] = {0}; play[P->kind](s, P, N, l, r, n); rub(s, P, l, r, n);
    static const float even[PX_KINDS] = {1.1f, 1.9f, 1.45f, 1.75f, 1.45f, 1.1f}; for (int j = 0; j < n; j++) L[j] += l[j] * even[P->kind], R[j] += r[j] * even[P->kind];      /* as loud as the wind instruments */
    for (int v = 0; v < PX_VOICES; v++) if (!(s->v[v].lp[0] > -50 && s->v[v].lp[0] < 50 && s->v[v].ph[0] > -9 && s->v[v].ph[0] < 9)) { memset(&s->v[v], 0, sizeof s->v[v]); memset(&s->amp[v], 0, sizeof s->amp[v]); }
}
