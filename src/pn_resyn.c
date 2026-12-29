/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "pn_resyn.h"
#include "pn_scale.h"
#include <math.h>
#include <string.h>
#define SR 48000.f
#define ENV 48                         /* points of an outline, 80 Hz to 12 kHz */
static float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
void pr_init(Pr *s) { memset(s, 0, sizeof *s); s->root = 220; PrFrame *r = &s->now; r->n = 12; r->f0 = r->hz[0] = 220; r->amp[0] = 1; for (int i = 0; i < 12; i++) { r->f[i] = 220 * (i + 1); r->a[i] = .1f / (i + 1); r->rms += .5f * r->a[i] * r->a[i]; } r->rms = sqrtf(r->rms); }      /* something plain to begin the very first note with */
void pr_quiet(Pr *s) { memset(s->v, 0, sizeof s->v); memset(s->ng, 0, sizeof s->ng); if (s->state == PR_RECORD) s->state = PR_LIVE; }
int pr_next(Pr *s) { if (s->state == PR_LIVE) s->len = 0, s->state = PR_RECORD; else if (s->state == PR_RECORD) s->pos = 0, s->state = s->len > 4 ? PR_PHRASE : PR_LIVE; else s->state = PR_LIVE; return s->state; }
float pr_seconds(const Pr *s) { return s->len * (float)PN_HOP / SR; }
static float ex(float f) { return clampf(log2f(f / 80) * (ENV - 1) / 7.2288f, 0, ENV - 1.001f); }
/* the outline over a frame's partials, in log amplitude */
static void outline(const PrFrame *r, float *e)
{
    float t[ENV]; int k = 0;
    for (int i = 0; i < ENV; i++) { float f = 80 * powf(2, i * 7.2288f / (ENV - 1)); while (k < r->n && r->f[k] < f) k++;
        if (!r->n) t[i] = -14; else if (!k) t[i] = logf(r->a[0] + 1e-6f); else if (k == r->n) t[i] = logf(r->a[k - 1] + 1e-6f) - 2.f * log2f(f / r->f[k - 1]);
        else { float x = (f - r->f[k - 1]) / (r->f[k] - r->f[k - 1] + 1e-6f), a = logf(r->a[k - 1] + 1e-6f), b = logf(r->a[k] + 1e-6f); t[i] = a + (b - a) * x; } }
    for (int i = 0; i < ENV; i++) e[i] = .25f * t[i ? i - 1 : 0] + .5f * t[i] + .25f * t[i < ENV - 1 ? i + 1 : i];
}
static float at(const float *e, float f) { float x = ex(f); int i = (int)x; return e[i] + (e[i + 1] - e[i]) * (x - i); }
typedef struct { float src, f, a; } Part;
static int add(Part *p, int n, float src, float f, float a) { if (n < 2 * PR_OSC && f > 20 && f < 15000 && a > 1e-6f) p[n].src = src, p[n].f = f, p[n++].a = a; return n; }
static void target(Pr *s, const PrParams *P, const PrFrame *r, const float *e, int v, float shift, float vol, float keep)
{
    static _Thread_local Part p[2 * PR_OSC]; int n = 0; float form = powf(2, P->formant / 12);
    int most = 3 + (int)(P->detail * (PN_PARTIALS - 3) + .5f); float floor_ = 0;
    if (r->n > most) { float t[PN_PARTIALS]; memcpy(t, r->a, r->n * sizeof *t); for (int i = 0; i < most; i++) { int m = i; for (int j = i + 1; j < r->n; j++) if (t[j] > t[m]) m = j; float x = t[i]; t[i] = t[m]; t[m] = x; } floor_ = t[most - 1]; }
    float f0 = r->f0 > 0 ? r->f0 : s->root, bend = powf(2, .5f * P->spread);
    float was = 1e-12f, is = 1e-12f;
    for (int i = 0; i < r->n; i++) if (r->a[i] >= floor_) {
        float q = r->f[i]; if (P->spread != 0 && q > f0) q = f0 * powf(q / f0, bend);
        q *= shift; float g = fabsf(shift - 1) + fabsf(form - 1) < 1e-4f ? 1 : expf(clampf(at(e, q / form) - at(e, r->f[i]), -5, 3)); n = add(p, n, r->f[i], q, r->a[i] * g); was += r->a[i] * r->a[i]; is += r->a[i] * r->a[i] * g * g; }
    { float g = clampf(sqrtf(was / is), .1f, 3); for (int i = 0; i < n; i++) p[i].a *= g; }       /* moved, but no louder */
    const int own = n; int nv = 0; float loud = 0; for (int i = 0; i < PN_VOICES; i++) if (r->hz[i] > 0) nv++, loud += r->amp[i];
    if (nv && (P->harm > 0 || P->sub > 0)) { float lev = r->rms * 1.1f / sqrtf(nv);
        for (int i = 0; i < PN_VOICES; i++) if (r->hz[i] > 0) { float h = r->hz[i], l = lev * r->amp[i];
            /* names (src) well away from the sound's own partials, and from each other: each keeps its oscillator through a slide */
            if (P->harm > 0) for (int k = 2; k <= 16; k++) { float a = P->harm * l * .55f * powf(k, -.55f); int o = -1; for (int j = 0; j < own; j++) if (fabsf(p[j].src / (h * k) - 1) < .02f) o = j;
                if (o >= 0) p[o].a += a;                                          /* it has one there: made stronger, where a second would beat with it or cancel it */
                else n = add(p, n, 1e6f * (1 + i) + 1e4f * k, h * k * shift * (P->spread != 0 ? powf(k, bend - 1) : 1), a); }
            if (P->sub > 0) for (int k = 1; k <= 5; k += 2) n = add(p, n, 1e7f * (1 + i) + 1e5f * k, h * .5f * k * shift, P->sub * l * .9f / k); } }
    if (P->pull > 0) for (int i = 0; i < n; i++) { float m = 69 + 12 * log2f(p[i].f / 440); int k = ps_snap(P->scale, P->key, (int)clampf(lrintf(m), 0, 127)); m += (k + P->tune[k % 12] - m) * P->pull; p[i].f = 440 * powf(2, (m - 69) / 12); }
    int up[PR_OSC] = {0}; static _Thread_local char done[2 * PR_OSC]; memset(done, 0, sizeof done);
    float ca = 1 - keep, cf = 1 - .9f * keep;
    for (int i = 0; i < n; i++) { int b = -1; float bd = .045f; for (int j = 0; j < PR_OSC; j++) if (!up[j] && (s->v[v].o[j].a > 1e-6f || s->v[v].o[j].ta > 0)) { float d = p[i].src >= 1e5f ? (fabsf(s->v[v].o[j].src - p[i].src) < 1 ? 0 : 1) : fabsf(s->v[v].o[j].src / p[i].src - 1); if (d < bd) bd = d, b = j; }
        if (b >= 0) { up[b] = 1; done[i] = 1; s->v[v].o[b].src = p[i].src; s->v[v].o[b].tf += (p[i].f - s->v[v].o[b].tf) * cf; s->v[v].o[b].ta += (p[i].a * vol - s->v[v].o[b].ta) * ca; } }
    for (int j = 0; j < PR_OSC; j++) if (!up[j]) { s->v[v].o[j].ta *= keep; if (s->v[v].o[j].ta < 2e-6f) s->v[v].o[j].ta = 0; }
    for (int i = 0; i < n; i++) if (!done[i]) { int b = -1; float q = p[i].a * vol * ca; for (int j = 0; j < PR_OSC; j++) if (!up[j] && s->v[v].o[j].a < q) q = s->v[v].o[j].a, b = j;       /* a free one, or the faintest of the tails */
        if (b < 0) continue;
        if (s->v[v].o[b].a > 1e-4f) continue;                                          /* still sounding: it would click */
        up[b] = 1; s->v[v].o[b].src = p[i].src; s->v[v].o[b].tf = s->v[v].o[b].f = p[i].f; s->v[v].o[b].ta = p[i].a * vol * ca; s->v[v].o[b].gen++; }
}
void pr_analyse(Pr *s, const PrParams *P, const Pn *in, float hz, float hz_now, PrOut *o)
{
    int keepit = 0; PrFrame *r = &s->live; const PnHeard *h = pn_heard(in); r->n = pn_partials(in, r->f, r->a, r->noise, &r->rms); if (!(h->level > 0)) { r->n = 0; memset(r->noise, 0, sizeof r->noise); }
    memcpy(r->hz, h->hz, sizeof r->hz); memcpy(r->amp, h->amp, sizeof r->amp); if (hz >= 0) { memset(r->hz, 0, sizeof r->hz); r->hz[0] = hz; r->amp[0] = 1; } r->f0 = 0; for (int i = 0; i < PN_VOICES; i++) if (r->hz[i] > 0 && (!r->f0 || r->hz[i] < r->f0)) r->f0 = r->hz[i];
    if (s->state == PR_RECORD) { if (s->len < PR_FRAMES) s->fr[s->len++] = *r; if (s->len == PR_FRAMES) pr_next(s); }
    if (!P->freeze) { if (s->state == PR_PHRASE) { s->now = s->fr[(int)s->pos]; s->pos += clampf(P->speed, -4, 4); while (s->pos >= s->len) s->pos -= s->len; while (s->pos < 0) s->pos += s->len; if (s->pos >= s->len) s->pos = 0; } else {      /* at the start of a note, and as it dies, the window is mostly something else: meanwhile the last whole moment's partials are kept, moved to the new one's pitch */
            keepit = hz >= 0 && P->blur <= 0 && s->now.f0 > 0 && (!r->n || r->rms < .6f * h->level || h->level < .4f * r->rms); if (!keepit) s->now = *r; } }
    r = &s->now; if (r->f0 > 0) s->root = r->f0;
    float e[ENV], keep = P->blur <= 0 ? 0 : powf(P->blur, .15f) * .995f, any = 0; outline(r, e);
    for (int v = 0; v < PR_VOICES; v++) {
        float shift = powf(2, P->pitch / 12), vol = !v; if (P->pull > 0 && P->nplay < 0 && hz >= 0 && hz_now > 0 && r->f0 > 0 && s->state != PR_PHRASE && !P->freeze) shift *= hz_now / r->f0; if (P->nplay >= 0) { vol = v < P->nplay ? P->vol[v] : 0; if (vol > 0) shift *= P->play[v] / s->root; }
        if (vol > 0) target(s, P, r, e, v, shift, vol, keep); else for (int j = 0; j < PR_OSC; j++) s->v[v].o[j].ta = s->v[v].o[j].ta < 2e-6f ? 0 : s->v[v].o[j].ta * keep;
        any += vol;
        for (int j = 0; j < PR_OSC; j++) { s->v[v].o[j].a = s->v[v].o[j].ta; s->v[v].o[j].f = s->v[v].o[j].tf; o->a[v][j] = s->v[v].o[j].ta; o->f[v][j] = s->v[v].o[j].tf; o->gen[v][j] = s->v[v].o[j].gen; } }
    /* the breath: noise in half-octave bands, moved with the formants */
    float nb = P->breath * (any > 1 ? 1 : any);
    for (int b = 0; b < PN_NBANDS; b++) { float x = b - P->formant / 6; int i = (int)floorf(x); float t = x - i, u = i >= 0 && i < PN_NBANDS ? r->noise[i] : 0, w = i + 1 >= 0 && i + 1 < PN_NBANDS ? r->noise[i + 1] : 0;
        o->noise[b] = s->ng[b] += (nb * (u + (w - u) * t) - s->ng[b]) * (1 - keep); }
    o->f0 = hz >= 0 && P->nplay < 0 && P->pull <= 0 && s->state != PR_PHRASE && !P->freeze ? r->f0 : 0;
    o->held = keepit && P->nplay < 0; o->rms = r->rms; o->follow = P->freeze || s->state == PR_PHRASE ? 0 : 1 - keep;
}
/* ---- the audio thread's half ---- */
void prr_init(PrRender *s) { memset(s, 0, sizeof *s); s->rng = 5; s->g = s->scale = 1; for (int b = 0; b < PN_NBANDS; b++) { float fc = fminf(PN_NLOW * powf(2, .5f * b + .25f), 20000), k = .35f, g = tanf(3.14159265f * fc / SR); s->bg[b] = g; s->ba[b] = 1 / (1 + g * (g + k)); s->bm[b] = k * sqrtf(3 * 24000 / (1.5708f * fc * k)); } }
void prr_new(PrRender *s, const PrOut *o)
{
    if (o->f0 > 0 && s->f0 > 0) { float q = o->f0 / s->f0; for (int v = 0; v < PR_VOICES; v++) for (int j = 0; j < PR_OSC; j++) s->f[v][j] *= q; s->scale /= q; } else if (o->f0 != s->f0) { for (int v = 0; v < PR_VOICES; v++) for (int j = 0; j < PR_OSC; j++) s->f[v][j] *= s->scale; s->scale = 1; }
    for (int v = 0; v < PR_VOICES; v++) for (int j = 0; j < PR_OSC; j++) if (o->gen[v][j] != s->gen[v][j]) s->gen[v][j] = o->gen[v][j], s->f[v][j] = o->f[v][j];
    s->f0 = o->f0; s->left = PN_HOP;
}
void prr_render(PrRender *s, const PrOut *o, float rms, float hz, float *L, float *R, int n)
{
    /* the partials are those of a moment ago; how loud they are, and at what pitch, is now's */
    float to = o->f0 > 0 && hz > 0 ? hz / o->f0 : o->f0 > 0 && s->scale > 0 ? s->scale : 1, sc0 = s->scale > 0 ? s->scale : to, sc1 = s->scale = to;
    float want = o->follow > 0 && o->rms > 1e-5f ? 1 + ((o->held && hz <= 0 ? 0 : clampf(rms / o->rms, 0, 3)) - 1) * o->follow : 1, dg = (want - s->g) / n;
    float st = s->left > n ? 1.f / s->left : 1.f / n; static _Thread_local float l[4096], r[4096]; if (n > 4096) n = 4096; memset(l, 0, n * 4); memset(r, 0, n * 4);
    for (int v = 0; v < PR_VOICES; v++) for (int j = 0; j < PR_OSC; j++) {
        float a = s->a[v][j], ta = o->a[v][j]; if (a < 1e-6f && ta <= 0) { s->a[v][j] = 0; continue; }
        float da = (ta - a) * st, f = s->f[v][j], df = (o->f[v][j] - f) * st, d = f * sc0 / SR, h = .5f * ((f + df * n) * sc1 - f * sc0) / n / SR, p0 = s->ph[v][j], pan = .5f + .11f * ((j * 7 % 5) - 2), gl = 2 * (1 - pan), gr = 2 * pan;
        for (int i = 0; i < n; i++) { float t = (float)i, p = p0 + t * (d + h * t); p -= floorf(p + .5f); float x = p * (8 - 16 * fabsf(p)), y = (a + da * t) * x * (.775f + .225f * fabsf(x)); l[i] += y * gl; r[i] += y * gr; }
        float t = (float)n; p0 += t * (d + h * t); s->ph[v][j] = p0 - floorf(p0 + .5f); s->a[v][j] = a + da * t; s->f[v][j] = f + df * t; }
    for (int b = 0; b < PN_NBANDS; b++) { float to = o->noise[b], g0 = s->ng[b], d = (to - g0) * st; if (to < 1e-6f && g0 < 1e-6f) continue;
        const float g = s->bg[b], a1 = s->ba[b], m = s->bm[b], pl = b & 1 ? .85f : 1.13f, pr = 1.98f - pl; float z0 = s->nz[b][0], z1 = s->nz[b][1];
        for (int i = 0; i < n; i++) { s->rng = s->rng * 1664525u + 1013904223u; float w = (int)s->rng / 2147483648.f, v3 = w - z1, v1 = a1 * z0 + a1 * g * v3, v2 = z1 + g * v1; z0 = 2 * v1 - z0; z1 = 2 * v2 - z1; g0 += d; float y = m * v1 * g0; l[i] += y * pl; r[i] += y * pr; }
        s->nz[b][0] = z0; s->nz[b][1] = z1; s->ng[b] = g0; }
    for (int i = 0; i < n; i++) { float g = s->g + dg * i; L[i] += l[i] * g; R[i] += r[i] * g; } s->g = want;
    s->left -= n; if (s->left < 0) s->left = 0;
}
