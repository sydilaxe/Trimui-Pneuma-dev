/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "pn_bank.h"
#include "pn_split.h"
#include <math.h>
#include <string.h>
#define R 12000.f
#define HOP 32                         /* 2.7 ms */
#define TAPS 32
#ifndef WIDE
#define WIDE .05f
#endif
#ifndef LATE
#define LATE 20
#endif
#ifndef STAY
#define STAY 20
#endif
#ifndef OLD
#define OLD 16
#endif
#ifndef PURE
#define PURE .2f
#endif
#define BOTH 60                        /* looks a note stays that shares its overtones with one under it: they beat, and the evidence comes and goes */
#define FADED .5f                      /* a note whose own tone is under this of what it was is over */
#define GONE 5                         /* looks until it goes then */
#define TAKE 10                        /* and until a new one may have its place */
#ifndef SAID
#define SAID 3
#endif
static float fir[TAPS];
void pb_init(Pb *s)
{
    memset(s, 0, sizeof *s); float sum = 0; for (int i = 0; i < TAPS; i++) { float t = i - (TAPS - 1) * .5f, x = 6.2831853f * 4900 / 48000 * t; fir[i] = sinf(x) / x * (.5f - .5f * cosf(6.2831853f * (i + .5f) / TAPS)); sum += fir[i]; } for (int i = 0; i < TAPS; i++) fir[i] /= sum;
    for (int b = 0; b < PB_BANDS; b++) { float f = s->fc[b] = 65.406f * powf(2, b / 12.f), t = 6.2831853f * f / R, a = 6.2831853f * f * HOP / R; float bw = f * WIDE; if (bw < 5) bw = 5; s->g[b] = 1 - expf(-3.14159265f * bw / R * 1.96f); s->wr[b] = cosf(t) * (1 - s->g[b]); s->wi[b] = sinf(t) * (1 - s->g[b]); s->cr[b] = cosf(a); s->ci[b] = -sinf(a); }
}
static void look(Pb *s, float level, float gate)
{
    float f[PB_BANDS], a[PB_BANDS], *pf = s->pf, pa[PB_BANDS], top = 0; int np = 0, nn = 0; s->looks++; float nf[PN_VOICES], na[PN_VOICES];
    for (int b = 0; b < PB_BANDS; b++) { float x = s->re[2][b], y = s->im[2][b], qr = x * s->lr[b] + y * s->li[b], qi = y * s->lr[b] - x * s->li[b], r = qr * s->cr[b] - qi * s->ci[b], i = qr * s->ci[b] + qi * s->cr[b]; f[b] = s->fc[b] + atan2f(i, r) * R / (6.2831853f * HOP); a[b] = 2 * sqrtf(x * x + y * y); s->lr[b] = x; s->li[b] = y; if (a[b] > top) top = a[b]; }
    if (level > gate) { for (int b = 1; b < PB_BANDS - 1; b++) if (a[b] >= a[b - 1] && a[b] > a[b + 1] && a[b] > .03f * top && fabsf(f[b] / s->fc[b] - 1) < .05f) pf[np] = f[b], s->pa[np] = a[b], pa[np++] = a[b]; nn = pn_pick(pf, pa, np, nf, na); }
    { float p = 0; for (int i = 0; i < np; i++) p += .5f * s->pa[i] * s->pa[i]; p /= s->e2 + 1e-12f; s->pure += ((p > 1 ? 1 : p) - s->pure) * .3f; }
    if (s->pure < PURE / (s->ease > 0 ? s->ease : 1)) nn = 0; const int more = s->firm > 0 ? s->firm : 0;
    if (s->hi > 0) { int j = 0; for (int i = 0; i < nn; i++) if (nf[i] > s->lo / 1.03f && nf[i] < s->hi * 1.03f) nf[j] = nf[i], na[j++] = na[i]; nn = j; }
    s->np = np; int used[PN_VOICES] = {0}; s->n = 0;
    for (int v = 0; v < PB_VOICES; v++) if (s->age[v]) { int b = -1; float bd = .05f; for (int i = 0; i < nn; i++) if (!used[i]) { float d = fabsf(log2f(nf[i] / s->nf[v])); if (d < bd) bd = d, b = i; }
        if (b >= 0) { used[b] = 1; float d = fabsf(log2f(nf[b] / s->nf[v])) * 40; s->nf[v] += (nf[b] - s->nf[v]) * (d > .6f ? .6f : d < .2f ? .2f : d); s->na[v] = na[b]; if (s->age[v] < 1000) s->age[v]++; s->miss[v] = 0; } else { float left = 0; for (int i = 0; i < np; i++) if (fabsf(pf[i] / s->nf[v] - 1) < .025f && s->pa[i] > left) left = s->pa[i];       /* not picked, but is it still there? If its own tone has faded it is over; if not, it may only be hidden */
                int both = 0; for (int u = 0; u < PB_VOICES; u++) if (u != v && s->on[u] && s->age[u] > s->miss[v] + OLD) { const float q = s->nf[v] / s->nf[u], k = rintf(q); both |= k > 1 && fabsf(q - k) < .02f * k; }       /* over a note it was sounding with: they beat */
                if (!s->on[v] || ++s->miss[v] > (s->age[v] > OLD ? left > FADED * s->na[v] ? both ? BOTH : STAY : GONE : 3) + 2 * more) s->age[v] = s->miss[v] = s->on[v] = 0; } }
    for (int i = 0; i < nn; i++) if (!used[i]) { int to = -1; for (int v = 0; v < PB_VOICES && to < 0; v++) if (!s->age[v]) to = v; if (to < 0) { for (int v = 0; v < PB_VOICES; v++) if (s->miss[v] >= TAKE && (to < 0 || s->miss[v] > s->miss[to])) to = v; if (to >= 0) s->miss[to] = s->on[to] = 0; }        /* all places taken: that of the one longest unheard */
        if (to >= 0) s->age[to] = 1, s->nf[to] = nf[i], s->na[to] = na[i]; }
    /* from silence a note is believed at once (three looks); beside others only when it is strong or has lasted: overtones and echoes flash */
    float t = 1e-9f; int were = 0; for (int v = 0; v < PB_VOICES; v++) if (s->age[v] >= SAID && s->na[v] > t) t = s->na[v];
    for (int v = 0; v < PB_VOICES; v++) if (s->on[v] && s->age[v] > OLD) were = 1;
    for (int v = 0; v < PB_VOICES; v++) { if (!s->on[v] && s->age[v] >= (were ? s->na[v] > .5f * t ? SAID + 3 : LATE : SAID) + 3 * more) s->on[v] = 1; int on = s->on[v] && s->age[v]; s->hz[v] = on ? s->nf[v] : 0; s->amp[v] = on ? sqrtf(s->na[v] / t) : 0; if (s->amp[v] > 1) s->amp[v] = 1; s->n += on; }
}
float pb_explains(const Pb *s, float hz, float *better)
{
    float all = 1e-12f, own = 0, sum = 0, w = 0, top = 0, self = 0, near[11] = {0}; for (int i = 0; i < s->np; i++) { float e = s->pa[i] * s->pa[i], q = s->pf[i] / hz, k = rintf(q); all += e; if (s->pa[i] > top) top = s->pa[i]; if (fabsf(q - 1) < .1f) self = s->pa[i]; if (k > 10) { own += e; continue; }      /* too close together to tell apart: no evidence against it */
        float d = fabsf(q - k); if (k < 1 || d > .3f || d > .09f * k) continue; { int j = (int)k; if (near[j] > 0) { float a = near[j] < e ? near[j] : e, b = near[j] < e ? e : near[j]; near[j] = b; own += b > e ? 0 : e - a; if (b > e) continue; } else near[j] = e, own += e; }      /* two at one place: the weaker belongs to someone else */
        if (d > .035f * k) continue;      /* on a slide the filters are a little behind, each by its own time */
        if (k <= 8) sum += e * q / k, w += e; }
    if (self < .04f * top) return *better = hz, 0;       /* a note is there at its own pitch: a chord's common period isn't */
    *better = w > .3f * own && w > 0 ? hz * sum / w : hz; return own / all;
}
void pb_process(Pb *s, const float *in, int n, float level, float gate)
{
    for (int i = 0; i < n; i++) {
        s->h[s->w] = s->h[s->w + TAPS] = in[i]; s->w = (s->w + 1) % TAPS; if (++s->k & 3) continue;
        float x = 1e-15f; for (int j = 0; j < TAPS; j++) x += fir[j] * s->h[s->w + j]; s->e2 += (x * x - s->e2) * .008f;
        for (int b = 0; b < PB_BANDS; b++) {      /* side by side, for the vector unit */
            float g = s->g[b], p = s->re[0][b], q = s->im[0][b], r = p * s->wr[b] - q * s->wi[b] + g * x, t = p * s->wi[b] + q * s->wr[b]; s->re[0][b] = r; s->im[0][b] = t;
            p = s->re[1][b]; q = s->im[1][b]; r = p * s->wr[b] - q * s->wi[b] + g * r; t = p * s->wi[b] + q * s->wr[b] + g * t; s->re[1][b] = r; s->im[1][b] = t;
            p = s->re[2][b]; q = s->im[2][b]; r = p * s->wr[b] - q * s->wi[b] + g * r; t = p * s->wi[b] + q * s->wr[b] + g * t; s->re[2][b] = r; s->im[2][b] = t; }
        if (++s->look >= HOP) s->look = 0, look(s, level, gate);
    }
}
/* does the note an octave over hz sound with it? Then every second overtone stands over those beside it: by how much (a logarithm), of the first three. One reed
 * by itself may have one of them loud, seldom all. -3: there is nothing to go by */
float pb_twin(const Pb *s, float hz)
{
    float l[8], top = 0, y = 0; const int m = hz * 7 < 5000 ? 3 : 2; for (int i = 0; i < s->np; i++) if (s->pa[i] > top) top = s->pa[i];
    if (top <= 0 || hz * 5 > 5000) return -3;
    for (int h = 1; h <= 2 * m + 1; h++) { const float t = hz * h; float a = 0; for (int i = 0; i < s->np; i++) if (fabsf(s->pf[i] - t) < t * (h == 1 ? .03f : .02f) && s->pa[i] > a) a = s->pa[i]; l[h] = logf(a / top + .01f); }
    for (int h = 2; h <= 2 * m; h += 2) y += l[h] - .5f * (l[h - 1] + l[h + 1]);
    if (l[2] < l[1] - .5f) return -1;       /* the upper note itself: under the lower one's first by more than 4 dB, it is an overtone */
    y /= m; return y < -3 ? -3 : y > 3 ? 3 : y;
}
