/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "pn_elec.h"
#include "pn_os.h"
#include <stdint.h>
#include <string.h>
#define SR 48000.f
#define TAU 6.2831853f
/* each instrument: its name, what it is, its own settings (name, what it does, where it starts) and how long it rings at first */
const PxKind px_kind[PX_KINDS] = {
    {"LIVE WIRE", "Raw: soft breath arcs and sputters, hard breath feeds back.", {{"Feedback", "How hard the loudspeaker howls back when you blow.", .5f}, {"Arcing", "How often the contact breaks when you play softly.", .5f}}, .3f},
    {"SWARM", "Seven wandering oscillators. Breath calls them into tune.", {{"Scatter", "How far they stray when you play softly.", .5f}, {"Wander", "How fast they stray.", .5f}}, .35f},
    {"MAGNETS", "Soft, its overtones drift and chatter. Breath locks them in.", {{"Magnetism", "How strongly they chatter, and how firmly breath holds them.", .5f}, {"Unrest", "How far from pure the overtones are, left alone.", .5f}}, .35f},
    {"PULSAR", "Beats at its own pitch. Blow harder: twice, 4, 8 times as fast.", {{"Blur", "From separate beats to one unbroken tone.", .5f}, {"Pulse speed", "From a slow pulse to a flutter.", .5f}}, .35f},
    {"SHORTWAVE", "Tones that come out of the static as you blow.", {{"Static", "How wide the static is that a tone comes out of. 0: none.", .4f}, {"Mistuning", "How far off the dial soft breath is.", .25f}}, .4f},
    {"FERAL", "Raw and unstable: puffs of breath kick it.", {{"Sync", "A second oscillator locked to the first; breath sweeps it.", .35f}, {"Snarl", "How hard it is driven.", .4f}, {"Tone", "How bright.", .45f}, {"Vactrol", "How slowly its gate closes.", .3f}}, .2f},
    {"VOLT", "Two saws through a wavefolder. Breath folds, and strains sharp.", {{"Fold", "How far it folds over on itself.", .3f}, {"Grit", "Fewer samples: coarser.", .2f}, {"Detune", "How far apart the saws are.", .35f}, {"Tone", "How bright.", .55f}}, .25f},
    {"HALO", "Soft tones that bloom, and breath ringing in glass.", {{"Shimmer", "How the upper tones drift.", .5f}, {"Resonance", "How long the breath rings.", .5f}, {"Air", "How much breath there is in it.", .35f}, {"Bloom", "How soon the upper tones open.", .5f}}, .6f},
    {"UNDER", "The note and its half, third and quarter: breath brings them in.", {{"Subs", "The tones underneath.", .5f}, {"Drive", "How hard it is driven.", .3f}, {"Tone", "How bright.", .4f}, {"Octave", "0: as played. Half: an octave down. Full: two.", .4f}}, .25f},
    {"VELVET", "Three warm saws that open with breath.", {{"Cutoff", "Where the filter starts.", .5f}, {"Spread", "How far apart the saws are.", .5f}, {"Swell", "How slowly it follows your breath.", .5f}, {"Warmth", "A tone underneath, and a softer edge.", .4f}}, .5f},
    {"LYRA", "Two oscillators that bend each other: from flute to chaos.", {{"Mod", "How far each bends the other.", .3f}, {"Sharp", "From triangles to squares.", .25f}, {"Detune", "How far apart they are.", .35f}, {"Drive", "How hard they are driven.", .3f}}, .4f},
    {"DOOM", "The same pair in a dirty chain that takes over as you blow.", {{"Chain", "Rip, tear, metal, flesh: a quarter of the way each.", .1f}, {"Mod", "How far each bends the other.", .3f}, {"Filth", "How soon the dirt takes over.", .4f}, {"Tone", "How bright.", .5f}}, .4f},
    {"FRASIL", "A drifting choir with breath ringing in it.", {{"Layers", "From three saws to single partials.", 0}, {"Souffle", "The breath in it: louder, then like glass.", .35f}, {"Motion", "How far everything drifts.", .4f}, {"Timbre", "How bright.", .5f}}, .65f}};
static inline float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static inline float rnd(Px *s) { s->rng = s->rng * 1664525u + 1013904223u; return (float)(int32_t)s->rng / 2147483648.f; }
static inline float sine(float p) { p -= floorf(p + .5f); float y = p * (8 - 16 * fabsf(p)); return y * (.775f + .225f * fabsf(y)); }       /* p in turns */
static inline float blep(float p, float d) { if (p < d) { p /= d; return p + p - p * p - 1; } if (p > 1 - d) { p = (p - 1) / d; return p * p + p + p + 1; } return 0; }
static inline float saw(float *p, float d) { *p += d; if (*p >= 1) *p -= 1; return 2 * *p - 1 - blep(*p, d); }
float px_tail(float x) { return .02f * powf(400, x); }
void px_init(Px *s) { memset(s, 0, sizeof *s); s->rng = 91; for (int v = 0; v < PX_VOICES; v++) { dm_start(&s->dm[v], v + 1); for (int i = 0; i < PX_P; i++) s->v[v].ph[i] = .5f + .5f * rnd(s), s->v[v].r[i] = rnd(s); } }

/* each note has an overloaded amplifier of its own. Softly blown the contact is bad and it arcs; hard, the loudspeaker comes back into the input at a harmonic */
static void wire(Px *s, const PxParams *P, const PxNote *N, float *L, float *R, int n)
{
    for (int v = 0; v < PX_VOICES; v++) { PxAmp *A = &s->amp[v]; float e = s->v[v].e, b = clampf(s->v[v].b, 0, 1); if (e < 1e-5f) { if (A->hp != 0) memset(A, 0, sizeof *A); continue; }
        float drive = 1.6f + 26 * P->dirt * P->dirt + 7 * b, back = P->p[0] * clampf(1.5f * b - .25f, 0, 1) * .95f, len = clampf(1 / clampf(s->v[v].f[0], 1e-4f, .2f) / (b > .8f ? 3 : 2) - 6, 4, 1020), lc = 1 - expf(-6.2831853f * (700 + 3500 * N[v].tone + 3500 * b) / SR), d = clampf(s->v[v].f[0], 1e-4f, .2f), pan = .5f + .16f * ((v * 3 % 8) / 3.5f - 1), wd = .5f - .38f * b, go = e * .95f;
        for (int j = 0; j < n; j++) {
            float y = saw(&s->v[v].ph[0], d), q = s->v[v].ph[0] + wd; if (q >= 1) q -= 1; y = .55f * y + .45f * (y - (2 * q - 1 - blep(q, d)));
            if (--s->v[v].n <= 0) { float bad = P->p[1] * (1 - clampf(1.3f * b, 0, 1)); s->v[v].gate = rnd(s) * .5f + .5f < .75f * bad ? .12f * (rnd(s) + 1) : 1; s->v[v].n = 40 + (int)((rnd(s) + 1) * (s->v[v].gate < 1 ? 250 : 1400)); }      /* an arc: broken off, for a few ms at a time */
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
        float b = clampf(s->v[v].b, 0, 1), far_ = P->p[0] * (9 * (1 - b) * (1 - b) * (1 - b) + .16f) + .03f, wr = (.0004f + .012f * P->p[1] * P->p[1]) * n / 16, d[7], c = clampf(250 * powf(2, 3.2f * N[v].tone + 3.2f * b) * sqrtf(N[v].hz / 220), 80, 15000), g = 1 - expf(-6.2831853f * c / SR), e = s->v[v].e * .3f, dr = 1 + 5 * P->dirt;
        for (int i = 0; i < 7; i++) { float *r = &s->v[v].r[i]; *r += rnd(s) * sqrtf(wr) - *r * wr * .5f; *r = clampf(*r, -1.6f, 1.6f); d[i] = clampf(s->v[v].f[0] * exp2f(far_ * (i ? *r : .05f * *r) / 12), 1e-4f, .2f); }
        float *z = s->v[v].lp; for (int j = 0; j < n; j++) { float l = 0, r = 0; for (int i = 0; i < 7; i++) { float y = saw(&s->v[v].ph[i], d[i]), p = i * (1 / 6.f); l += y * (1 - .8f * p); r += y * (.2f + .8f * p); }
            if (P->dirt > 0) { l = l * dr; l = l / (1 + .35f * fabsf(l)) * 1.15f; r = r * dr; r = r / (1 + .35f * fabsf(r)) * 1.15f; } float w = P->air * .5f * rnd(s); z[0] += (l + w - z[0]) * g; z[1] += (z[0] - z[1]) * g; z[2] += (r - w - z[2]) * g; z[3] += (z[2] - z[3]) * g; L[j] += z[1] * e; R[j] += z[3] * e; } }
}
/* a note and three companions, near a fifth, an octave and a twelfth of it but never quite. Breath is the magnet: soft, they drift and chatter; as it grows it pulls
 * them in step with the note, one after another, and at the full they are locked */
static void magnets(Px *s, const PxParams *P, const PxNote *N, float *L, float *R, int n)
{
    static const float ratio[4] = {1, 1.5f, 2, 3};
    for (int v = 0; v < PX_VOICES; v++) { float e = s->v[v].e, b = clampf(s->v[v].b, 0, 1); if (e < 1e-5f) continue; float *ph = s->v[v].ph, f = s->v[v].f[0], pull = P->p[0] * 2 * b * b * .12f, back = P->p[0] * (1 - b) * .9f, g = e * .5f, own = (.05f + .5f * N[v].tone + .8f * b) * .32f, w = 1 + 4 * P->dirt * (.3f + b), pan = .3f * ((v * 3 % 8) / 3.5f - 1); float df[4], am[4];
        for (int i = 1; i < 4; i++) { float *r = &s->v[v].r[i]; *r = clampf(*r + rnd(s) * .03f * n / 16 - *r * .0004f, -1, 1); df[i] = f * ratio[i] * (1 + (.004f + .05f * P->p[1]) * (*r + (i & 1 ? .4f : -.5f))); am[i] = (i == 2 ? .5f : .38f) * (.35f + .65f * b); }
        for (int j = 0; j < n; j++) { float push = 0, l = 0, r = 0;
            for (int i = 1; i < 4; i++) { float x = sine(ratio[i] * ph[0] - ph[i]); push -= x; ph[i] += df[i] + f * ratio[i] * pull * 4 * x; float y = sine(ph[i]) * am[i]; if (i & 1) l += y; else r += y; if (i == 3) l += .3f * y, r += .7f * y; }       /* theirs to the note; and a little of the note's to them, which is the chatter */
            ph[0] += f * (1 + .30f * back * push); if (ph[0] >= 2) { ph[0] -= 2; ph[1] -= 3; ph[2] -= 4; ph[3] -= 6; }
            float y = sine(ph[0] + own * s->v[v].lp[0]); s->v[v].lp[0] += (y - s->v[v].lp[0]) * .5f; float air = P->air * .3f * rnd(s) * b; l = y + l + air; r = y + r - air; if (P->dirt > 0) l = sine(.2f * w * l) / (.5f + .5f * w) * 1.8f, r = sine(.2f * w * r) / (.5f + .5f * w) * 1.8f;
            L[j] += l * g * (1 - pan); R[j] += r * g * (1 + pan); }
        for (int i = 1; i < 4; i++) if (fabsf(ph[i] - ratio[i] * ph[0]) > 4) ph[i] -= rintf(ph[i] - ratio[i] * ph[0]); }
}
/* each note beats at its own pitch, so many octaves down: two notes a fifth apart beat three against two. Harder breath beats twice, four, eight times as fast */
static void pulsar(Px *s, const PxParams *P, const PxNote *N, float *L, float *R, int n)
{
    float low = 1.1f * powf(2, 3 * P->p[1]); for (int v = 0; v < PX_VOICES; v++) { if (s->v[v].e < 1e-5f) continue; float *ph = s->v[v].ph, b = s->v[v].b, d = s->v[v].f[0];
        float hold = P->p[0] * P->p[0], idx = (.1f + 1.4f * N[v].tone * N[v].tone + 1.6f * b) * .16f, noise = P->air * .7f;
        if (N[v].fresh) ph[1] = 1;     /* a note begins on a beat */
        float rate = N[v].hz; while (rate > 2 * low) rate *= .5f; int fast = b > .85f ? 8 : b > .6f ? 4 : b > .32f ? 2 : 1; float beat = rate * fast / SR, fall = expf(-1 / (SR * (.012f + .16f / (rate * fast) + .9f * hold / rate)));
        for (int j = 0; j < n; j++) { ph[1] += beat; if (ph[1] >= 1) { ph[1] -= floorf(ph[1]); s->v[v].gate = 1; s->v[v].side = -s->v[v].side; if (s->v[v].side == 0) s->v[v].side = v & 1 ? 1 : -1; }
            s->v[v].gate *= fall; s->v[v].amp += ((s->v[v].gate > hold * .75f ? s->v[v].gate : hold * .75f) - s->v[v].amp) * .02f; ph[0] += d; if (ph[0] >= 1) ph[0] -= 1; ph[2] += d * 2.0009f; if (ph[2] >= 1) ph[2] -= 1; float g = s->v[v].amp, y = sine(ph[0] + idx * (.3f + g) * sine(ph[2] + .1f * s->v[v].lp[0]));
            if (P->dirt > 0) { float w = 1 + 6 * P->dirt * g; y = sine(.25f * w * y); } y += noise * g * g * rnd(s); s->v[v].lp[0] = y; y *= g * s->v[v].e * .8f; s->v[v].r[1] += (s->v[v].side * .38f - s->v[v].r[1]) * .004f; L[j] += y * (.5f - s->v[v].r[1]) * 1.3f; R[j] += y * (.5f + s->v[v].r[1]) * 1.3f; } }
}
/* a note is a band of static around each of its harmonics, and breath draws the bands in until they are tones. It is one sound all the way, not a tone over a
 * hiss: each harmonic's phase is shaken, less and less */
static void shortwave(Px *s, const PxParams *P, const PxNote *N, float *L, float *R, int n)
{
    for (int v = 0; v < PX_VOICES; v++) { float e = s->v[v].e; if (e < 1e-5f) continue; float b = clampf(s->v[v].b, 0, 1), far_ = 1 - b, width = 3200 * P->p[0] * P->p[0] * far_ * far_ * far_ + 60 * P->p[0] * far_, fade = .8f * clampf(1.4f * far_, 0, 1), hz = s->v[v].f[0] * SR, pan = .5f + .3f * ((v * 5 % 8) / 3.5f - 1), tl = 1.55f - .8f * N[v].tone - .35f * b;
        s->v[v].r[0] += rnd(s) * .02f - s->v[v].r[0] * .0006f; s->v[v].r[1] += n / SR * (.11f + .05f * v); s->v[v].r[1] -= floorf(s->v[v].r[1]); float shift = P->p[1] * P->p[1] * far_ * far_ * far_ * 700 * (.6f + clampf(s->v[v].r[0], -.6f, .6f)) * (v & 1 ? -1 : 1);
        for (int i = 0; i < 8; i++) { float f = hz * (i + 1) + shift, shake = sqrtf(3 * width * (1 + .4f * i) / (TAU * SR)), a = powf(i + 1, -tl) * (1 - fade * (.5f + .5f * sine(s->v[v].r[1] + .13f * i))) * e * .6f, a0 = s->v[v].a[i], da, ph = s->v[v].ph[i], d = f / SR; if (fabsf(f) > 11000) a = 0; da = (a - a0) * .2f / n; if (a0 < 1e-6f && a < 1e-6f) continue;
            for (int j = 0; j < n; j++) { ph += d + shake * rnd(s); float y = sine(ph) * a0; a0 += da; L[j] += y * (1 - pan); R[j] += y * pan; } s->v[v].ph[i] = ph - floorf(ph); s->v[v].a[i] = a0; }
        if (P->air > 0 || P->dirt > 0) { float w = P->air * .15f * e * far_, g = 1 + 4 * P->dirt; for (int j = 0; j < n; j++) { s->v[v].lp[0] += (rnd(s) - s->v[v].lp[0]) * .35f; L[j] += w * s->v[v].lp[0]; R[j] += w * s->v[v].lp[0]; } (void)g; } }
    if (P->dirt > 0) { float g = 1 + 5 * P->dirt, k = (1 + .5f * P->dirt) / g * (1 + 1.6f * P->dirt); for (int j = 0; j < n; j++) { L[j] = L[j] * g / (1 + .6f * fabsf(L[j] * g)) * k; R[j] = R[j] * g / (1 + .6f * fabsf(R[j] * g)) * k; } }
}
/* the engines of DM48 Engine: a voice each, set side by side */
static void dm48(Px *s, const PxParams *P, const PxNote *N, float *L, float *R, int n)
{
    for (int v = 0; v < PX_VOICES; v++) { float e = s->v[v].e, e0 = s->v[v].e0, o[16]; if (e < 1e-5f && e0 < 1e-5f) { if (s->v[v].side != 0) dm_start(&s->dm[v], v + 1), s->v[v].side = 0; continue; } s->v[v].side = 1; dm_play(P->kind - PX_OWN, &s->dm[v], N[v].hz, e0, e, N[v].tone, P->p, .2f, o, n);
        float pan = .22f * ((v * 3 % 8) / 3.5f - 1), g = 1 + 6 * P->dirt * P->dirt, w = P->air * .22f * s->v[v].b * e; for (int j = 0; j < n; j++) { float y = o[j] + w * rnd(s); if (P->dirt > 0) y = tanhf(y * g * 1.5f) * .72f; L[j] += y * (1 - pan); R[j] += y * (1 + pan); } }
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
    for (int v = 0; v < PX_VOICES; v++) { float to = N[v].on ? N[v].breath : 0, *e = &s->v[v].e; s->v[v].e0 = *e; *e += ((P->kind >= PX_OWN ? powf(to, .8f) : sqrtf(to) * .75f + to * .25f) - *e) * (to > *e ? rise : fall); if (!N[v].on && *e < 2e-4f) *e = 0; s->v[v].b += ((N[v].on ? to : s->v[v].b * .999f) - s->v[v].b) * quick; s->v[v].f[0] = N[v].hz / SR; }
    static void (*const play[PX_OWN])(Px *, const PxParams *, const PxNote *, float *, float *, int) = {wire, swarm, magnets, pulsar, shortwave}; float l[16] = {0}, r[16] = {0}; (P->kind < PX_OWN ? play[P->kind] : dm48)(s, P, N, l, r, n); rub(s, P, l, r, n);
    static const float even[PX_KINDS] = {1.1f, 1.9f, 1.45f, 1.45f, 1.75f, 1.9f, 1.3f, 1.25f, 1.35f, 1.6f, 1.6f, 1.75f, 1.5f}; for (int j = 0; j < n; j++) L[j] += l[j] * even[P->kind], R[j] += r[j] * even[P->kind];      /* as loud as the wind instruments */
    for (int v = 0; v < PX_VOICES; v++) if (!(s->v[v].lp[0] > -50 && s->v[v].lp[0] < 50 && s->v[v].ph[0] > -9 && s->v[v].ph[0] < 9)) { memset(&s->v[v], 0, sizeof s->v[v]); memset(&s->amp[v], 0, sizeof s->amp[v]); } else if (P->kind >= PX_OWN && !(fabsf(s->dm[v].z[0]) < 50 && fabsf(s->dm[v].z[8]) < 50 && fabsf(s->dm[v].line[s->dm[v].w]) < 50)) dm_start(&s->dm[v], v + 1);
}
