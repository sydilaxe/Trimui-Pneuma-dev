/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The player under pn_flex: a sample's time, pitch and formants, each by itself, one voice. Two ways: bands that repeat or leave out cycles,
 * each by itself, and grains of one period. */
#include "pn_flexv.h"

#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#ifdef __aarch64__
#include <arm_neon.h>
#endif

#define PI 3.14159265358979323846
#define TAPS 8
#define PHASES 128
#define HOP 256             /* frames for one entry of a band's levels */
#define FFT_MAX 65536

enum { SEG_ATTACK = 1,      /* an attack: always played, once */
       SEG_REST = 2 };      /* what is left before an attack, less than a piece */

typedef struct { uint32_t at; uint16_t frac; uint8_t score, flags; } Seg;      /* starts at + frac/65536 frames */
typedef struct {
    float mid, low, high;   /* Hz */
    float scale;
    int32_t shift, len;     /* kept at rate >> shift */
    uint32_t data, seg, nseg, level;    /* offsets from the sample's start */
} Band;

struct VpSample {           /* one block of memory, all offsets */
    uint32_t bytes;
    int32_t type, grainy, channels, rate, frames, nband, nlevel;
    float note;
    uint32_t attack, nattack;
    Band band[VP_MAX_BANDS];
};

static const void *at_offset(const VpSample *s, uint32_t o) { return (const char *)s + o; }
static double seg_at(const Seg *g) { return g->at + g->frac / 65536.0; }

/* ---- tables ----------------------------------------------------------------------------------------------------- */

static float taps[PHASES][2 * TAPS];            /* the weights for a place between two samples, and the way to the next place's */
static float tw_re[FFT_MAX / 2], tw_im[FFT_MAX / 2];
static float half_db[512];                      /* i / 2 - 128 dB */
static pthread_once_t tables_once = PTHREAD_ONCE_INIT;

static void tables(void)
{
    double t[PHASES + 1][TAPS];
    for (int p = 0; p <= PHASES; p++) {
        double sum = 0;
        for (int i = 0; i < TAPS; i++) {
            double x = i - (TAPS / 2 - 1) - (double)p / PHASES, w = x / (TAPS / 2);
            t[p][i] = fabs(x) < 1e-9 ? 1 : sin(PI * x) / (PI * x);
            sum += t[p][i] *= fabs(w) >= 1 ? 0 : 0.40 + 0.49 * cos(PI * w) + 0.11 * cos(2 * PI * w);
        }
        for (int i = 0; i < TAPS; i++) t[p][i] /= sum;
    }
    for (int p = 0; p < PHASES; p++)
        for (int i = 0; i < TAPS; i++) taps[p][i] = (float)t[p][i], taps[p][TAPS + i] = (float)(t[p + 1][i] - t[p][i]);
    for (int i = 0; i < FFT_MAX / 2; i++) tw_re[i] = (float)cos(2 * PI * i / FFT_MAX), tw_im[i] = (float)-sin(2 * PI * i / FFT_MAX);
    for (int i = 0; i < 512; i++) half_db[i] = (float)pow(10, (0.5 * i - 128) / 20);
}
static void make_tables(void) { pthread_once(&tables_once, tables); }

static inline float from_db(float db)
{
    float x = 2 * (db + 128);
    x = x < 0 ? 0 : x > 510 ? 510 : x;
    int i = (int)x;
    return half_db[i] + (x - (float)i) * (half_db[i + 1] - half_db[i]);
}

/* ---- reading between samples ---------------------------------------------------------------------------------- */

/* n values, the first at pos and each step further, for each channel. What is kept (d, 16 bits; or f) ends at len; there is
 * silence around it. x and y need room for 3 more: they are made four at a time. */
#define ONE 4294967296.0
static inline __attribute__((always_inline)) void read_any(const int16_t *d, const float *f, int len, int ch, double pos, double step, int n,
                                                           float *x, float *y)
{
    int64_t p = (int64_t)floor(pos * ONE), s = (int64_t)(step * ONE);
    int64_t last = p + ((n + 3) & ~3) * s, lo = p < last ? p : last, hi = p < last ? last : p;
    if ((lo >> 32) < TAPS / 2 - 1 || (hi >> 32) + TAPS / 2 + 1 > len) {
        for (int i = 0; i < n; i++, p += s) {
            int64_t at = (p >> 32) - (TAPS / 2 - 1);
            const float *t = taps[(p >> 25) & (PHASES - 1)];
            float part = (float)(p & 0x1ffffff) * (1 / 33554432.0f), a = 0, b = 0;
            for (int k = 0; k < TAPS; k++, at++) {
                if (at < 0 || at >= len) continue;
                float w = t[k] + part * t[TAPS + k];
                a += w * (d ? (float)d[at * ch] : f[at * ch]);
                if (ch == 2) b += w * (d ? (float)d[at * 2 + 1] : f[at * 2 + 1]);
            }
            x[i] = a;
            if (ch == 2) y[i] = b;
        }
        return;
    }
#ifdef __aarch64__
    for (int i = 0; i < n; i += 4) {
        float32x4_t a[4], b[4];
        for (int q = 0; q < 4; q++, p += s) {
            int64_t at = (p >> 32) - (TAPS / 2 - 1);
            const float *t = taps[(p >> 25) & (PHASES - 1)];
            float part = (float)(int32_t)(p & 0x1ffffff) * (1 / 33554432.0f);
            float32x4_t w0 = vfmaq_n_f32(vld1q_f32(t), vld1q_f32(t + 8), part), w1 = vfmaq_n_f32(vld1q_f32(t + 4), vld1q_f32(t + 12), part);
            if (ch == 1) {
                float32x4_t u, v;
                if (d) {
                    int16x8_t z = vld1q_s16(d + at);
                    u = vcvtq_f32_s32(vmovl_s16(vget_low_s16(z))), v = vcvtq_f32_s32(vmovl_high_s16(z));
                } else {
                    u = vld1q_f32(f + at), v = vld1q_f32(f + at + 4);
                }
                a[q] = vfmaq_f32(vmulq_f32(w0, u), w1, v);
            } else {
                int16x8x2_t z = vld2q_s16(d + 2 * at);
                a[q] = vfmaq_f32(vmulq_f32(w0, vcvtq_f32_s32(vmovl_s16(vget_low_s16(z.val[0])))), w1, vcvtq_f32_s32(vmovl_high_s16(z.val[0])));
                b[q] = vfmaq_f32(vmulq_f32(w0, vcvtq_f32_s32(vmovl_s16(vget_low_s16(z.val[1])))), w1, vcvtq_f32_s32(vmovl_high_s16(z.val[1])));
            }
        }
        vst1q_f32(x + i, vpaddq_f32(vpaddq_f32(a[0], a[1]), vpaddq_f32(a[2], a[3])));
        if (ch == 2) vst1q_f32(y + i, vpaddq_f32(vpaddq_f32(b[0], b[1]), vpaddq_f32(b[2], b[3])));
    }
#else
    for (int i = 0; i < n; i++, p += s) {
        int64_t at = (p >> 32) - (TAPS / 2 - 1);
        const float *t = taps[(p >> 25) & (PHASES - 1)];
        float part = (float)(int32_t)(p & 0x1ffffff) * (1 / 33554432.0f), a = 0, b = 0;
        for (int k = 0; k < TAPS; k++) {
            float w = t[k] + part * t[TAPS + k];
            a += w * (d ? (float)d[(at + k) * ch] : f[(at + k) * ch]);
            if (ch == 2) b += w * (d ? (float)d[(at + k) * 2 + 1] : f[(at + k) * 2 + 1]);
        }
        x[i] = a;
        if (ch == 2) y[i] = b;
    }
#endif
}
static __attribute__((noinline)) void read_mono(const int16_t *d, int len, double pos, double step, int n, float *x) { read_any(d, NULL, len, 1, pos, step, n, x, NULL); }
static __attribute__((noinline)) void read_stereo(const int16_t *d, int len, double pos, double step, int n, float *x, float *y) { read_any(d, NULL, len, 2, pos, step, n, x, y); }
static void read_run(const int16_t *d, int len, int ch, double pos, double step, int n, float *x, float *y)
{
    if (ch == 1) read_mono(d, len, pos, step, n, x);
    else read_stereo(d, len, pos, step, n, x, y);
}

/* ---- Fourier ---------------------------------------------------------------------------------------------------- */

/* In place, n up to FFT_MAX; a and b are room for n each. For the inverse, swap re and im (and it is n times too loud). */
static void fft(float *restrict re, float *restrict im, float *restrict a, float *restrict b, int n)
{
    float *xr = re, *xi = im, *yr = a, *yi = b;
    int each = FFT_MAX / n;
    for (int l = n / 2, m = 1; l >= 1; l >>= 1, m <<= 1) {
        for (int j = 0; j < l; j++) {
            float wr = tw_re[j * m * each], wi = tw_im[j * m * each];
            const float *restrict pr = xr + j * m, *restrict pi = xi + j * m, *restrict qr = pr + l * m, *restrict qi = pi + l * m;
            float *restrict ur = yr + 2 * j * m, *restrict ui = yi + 2 * j * m, *restrict vr = ur + m, *restrict vi = ui + m;
            for (int k = 0; k < m; k++) {
                float dr = pr[k] - qr[k], di = pi[k] - qi[k];
                ur[k] = pr[k] + qr[k], ui[k] = pi[k] + qi[k];
                vr[k] = wr * dr - wi * di, vi[k] = wr * di + wi * dr;
            }
        }
        float *t = xr; xr = yr, yr = t;
        t = xi; xi = yi, yi = t;
    }
    if (xr != re) memcpy(re, xr, sizeof *re * (size_t)n), memcpy(im, xi, sizeof *im * (size_t)n);
}

/* ---- encoding -------------------------------------------------------------------------------------------------- */

/* Calls fn(i, ud) for each i below n, from up to `threads` threads. */
typedef struct { int n, next; void (*fn)(int, void *); void *ud; } Work;
static void *work(void *p)
{
    Work *w = p;
    for (int i; (i = __atomic_fetch_add(&w->next, 1, __ATOMIC_RELAXED)) < w->n;) w->fn(i, w->ud);
    return NULL;
}
static void each(int n, int threads, void (*fn)(int, void *), void *ud)
{
    Work w = {n, 0, fn, ud};
    pthread_t t[8];
    int made = 0;
    while (made < threads - 1 && made < 8 && made < n - 1 && !pthread_create(&t[made], NULL, work, &w)) made++;
    work(&w);
    while (made) pthread_join(t[--made], NULL);
}

static double dot(const float *restrict p, const float *restrict q, int n)
{
    float s[8] = {0};
    int i = 0;
    for (; i + 8 <= n; i += 8) for (int k = 0; k < 8; k++) s[k] += p[i + k] * q[i + k];
    for (; i < n; i++) s[0] += p[i] * q[i];
    return (double)(s[0] + s[1] + s[2] + s[3]) + (double)(s[4] + s[5] + s[6] + s[7]);
}

/* How much of the frequency hz is in band b: the bands add up to 1 everywhere. */
static double weight(const Band *b, int n, int i, double hz)
{
    if (hz <= b[i].mid) {
        if (i == 0 || hz <= 0) return i == 0;
        double x = log2(b[i].mid / hz) / log2(b[i].mid / b[i - 1].mid);
        return x >= 1 ? 0 : 0.5 + 0.5 * cos(PI * x);
    }
    if (i == n - 1) return 1;
    double x = log2(hz / b[i].mid) / log2(b[i + 1].mid / b[i].mid);
    return x >= 1 ? 0 : 0.5 + 0.5 * cos(PI * x);
}

/* All that grows while encoding. */
typedef struct { char *p; size_t n, room; int failed; } Buf;

static uint32_t put(Buf *b, const void *from, size_t n)
{
    size_t at = (b->n + 7) & ~(size_t)7;
    if (at + n > b->room) {
        size_t room = (at + n) * 5 / 4 + 65536;
        char *p = room < 0xF0000000u ? realloc(b->p, room) : NULL;
        if (!p) { b->failed = 1; return 0; }
        memset(p + b->n, 0, room - b->n);
        b->p = p, b->room = room;
    }
    if (from) memcpy(b->p + at, from, n);
    b->n = at + n;
    return (uint32_t)at;
}

static int put_seg(Buf *b, double at, double score, int flags)
{
    Seg g = {.at = (uint32_t)at, .score = (uint8_t)(score * 255), .flags = (uint8_t)flags};
    g.frac = (uint16_t)((at - g.at) * 65536);
    /* one after the other, without the gaps that put leaves: a Seg is 8 bytes */
    put(b, &g, sizeof g);
    return 1;
}

typedef struct { const float *x; const double *e; int ch, len; } Sound;    /* e: the energy before each frame */

static double *energy(const float *x, int ch, int len)
{
    double *e = malloc(sizeof *e * ((size_t)len + 1)), sum = 0;
    if (!e) return NULL;
    for (int i = 0; i < len; i++) {
        e[i] = sum;
        for (int c = 0; c < ch; c++) sum += (double)x[i * ch + c] * x[i * ch + c];
    }
    e[len] = sum;
    return e;
}

/* How alike the pieces of w frames at a and a + lag are, -1 to 1; *ratio: of their loudness, up to 1. */
static double alike(const Sound *s, int a, int lag, int w, double *ratio)
{
    if (a + lag + w > s->len) w = s->len - a - lag;
    if (w < 4) { *ratio = 0; return 0; }
    double ab = dot(s->x + a * s->ch, s->x + (a + lag) * s->ch, w * s->ch), aa = s->e[a + w] - s->e[a] + 1e-12, bb = s->e[a + lag + w] - s->e[a + lag] + 1e-12;
    *ratio = sqrt(aa < bb ? aa / bb : bb / aa);
    return ab / sqrt(aa * bb);
}

/* The lag from lo to hi that is most alike, between samples; *score as alike. */
static double best_lag(const Sound *s, int a, int lo, int hi, int w, double *score)
{
    double best = -2, r, ratio = 0, lag = lo;
    int at = lo;
    for (int d = lo; d <= hi; d++) {
        double v = alike(s, a, d, w, &r) - 0.05 * (d - lo) / (hi - lo + 1);     /* short ones follow time better */
        if (v > best) best = v, at = d;
    }
    double v0 = alike(s, a, at, w, &ratio);
    lag = at;
    if (at > lo && at < hi) {
        double a0 = alike(s, a, at - 1, w, &r), a1 = alike(s, a, at + 1, w, &r), c = a0 - 2 * v0 + a1;
        if (c < -1e-9) lag += 0.5 * (a0 - a1) / c;
    }
    *score = v0 > 0 ? v0 * ratio : 0;
    return lag;
}

/* Cuts a band into pieces that can be repeated or left out: from each start, on to where the sound is most like at the
 * start. attack: where attacks are; they and what is left before one are pieces of their own. */
static uint32_t cut(Buf *b, const Sound *x, double k, const Band *band, int frames, int rate, const uint32_t *attack, int nattack,
                    const VpEar *ear, int near_)
{
    double kept = rate / k;                                             /* the rate of x */
    double cycle = kept / band->mid, slow = kept / fmax(band->low, 30);
    /* Low bands hold single notes of a chord, and only a piece that all of them fit in goes round without a seam:
     * those may be long. High ones follow the sound's outline, which needs short ones. */
    int lo = (int)fmax(fmax(3 * cycle, 1.2 * slow), 0.005 * kept);
    int hi = lo + (int)(fmin(fmax(18 * cycle, 0.02 * kept), 0.07 * kept));
    int w = (int)fmax(fmin(fmax(10 * cycle, 0.008 * kept), 0.03 * kept), 2 * slow);
    if (lo < 4) lo = 4;
    if (hi < lo + 4) hi = lo + 4;
    double hold = fmin(fmax(0.008 * rate, 2.0 * rate / band->mid), 0.03 * rate), t = 0;     /* how long an attack is */
    uint32_t n = 0;
    int a = 0;
    while (t < frames) {
        while (a < nattack && attack[a] < t) a++;
        double stop = a < nattack ? (double)attack[a] : frames;
        if (a < nattack && t == attack[a]) {
            double next = a + 1 < nattack ? (double)attack[a + 1] : frames;
            n += (uint32_t)put_seg(b, t, 0, SEG_ATTACK);
            t = fmin(t + hold, next);
            a++;
            continue;
        }
        /* One note, and it is known: every band goes by whole periods of it, so that they stay together and what two of them share isn't weakened. (And there
         * is little to look for.) Else each finds its own */
        double score = 0, d; const float hz = ear && near_ > 0 ? ear[(int)fmin((t + 0.5 * (lo + hi) / 2 * k) / VP_EAR, near_ - 1)].hz : 0;
        const double per = hz > 0 ? kept / hz : 0; const int many = per > 0 ? (int)ceil(lo / per) : 0;
        if (many > 0 && many * per <= fmax(hi, 2 * per)) { double top = -9; d = 0; const int a0 = (int)(t / k); for (int q = many; q == many || q * per <= hi; q++) { double r, v = alike(x, a0, (int)lrint(q * per), w, &r) - 0.05 * (q * per - lo) / (hi - lo); if (v > top) top = v, d = q * per; }
            const int c = (int)lrint(d), e = (int)fmax(0.3 * per < 0.02 * d ? 0.3 * per : 0.02 * d, 1); d = best_lag(x, a0, c - e < 2 ? 2 : c - e, c + e, w, &score) * k; }
        else d = best_lag(x, (int)(t / k), lo, hi, w, &score) * k;
        if (n && stop - t < 1) {                                        /* nothing worth a piece */
            t = stop;
        } else if (t + d >= stop) {
            n += (uint32_t)put_seg(b, t, 0, SEG_REST);
            t = stop;
        } else {
            n += (uint32_t)put_seg(b, t, score, 0);
            t += d;
        }
        if (b->failed) return 0;
    }
    put_seg(b, frames, 0, SEG_REST);                                    /* the end of the last one */
    return n;
}

/* The grainy way: a piece goes from one crossing of zero to a later one the same way up, and the joins are hard. So it has to be found in the wave, and
 * where the wave isn't the same again, that is heard: as a grain. Lengths are in cycles of the band. */
static double cross(const Sound *s, double from, double to, int up)
{
    for (int i = from < 0 ? 0 : (int)from; i + 1 < s->len && i < to; i++) { const float a = s->x[i], b = s->x[i + 1]; if (up ? a <= 0 && b > 0 : a >= 0 && b < 0) { const double at = i + (double)a / (a - b); if (at >= from && at < to) return at; } }
    return -1;
}
static uint32_t cut_grainy(Buf *b, const Sound *x, double k, const Band *band, int frames, int rate, const uint32_t *attack, int nattack)
{
    const double kept = rate / k, cycle = kept / band->mid, lo = fmax(2.5 * cycle, 0.004 * kept), hi = fmin(fmax(12 * cycle, 0.014 * kept), 0.05 * kept); const int w = (int)fmax(3 * cycle, 8); double t = 0; uint32_t n = 0; int a = 0;
    while (t < frames) {
        while (a < nattack && attack[a] < t) a++;
        if (a < nattack && t == attack[a]) { const double next = ++a < nattack ? (double)attack[a] : frames; n += (uint32_t)put_seg(b, t, 0, SEG_ATTACK); t = fmin(t + 0.02 * rate, next); continue; }
        const double stop = a < nattack ? (double)attack[a] : frames, at = t / k; const int i0 = (int)at, up = i0 + 1 < x->len ? x->x[i0 + 1] >= x->x[i0] : 1; double best = -1, lag = 0, r;
        for (double z = at + lo; best < 0.98 && (z = cross(x, z, at + hi, up)) >= 0; z += 1) { const double v = alike(x, i0, (int)lrint(z - at), w, &r) * r; if (v > best) best = v, lag = z - at; }
        if (lag <= 0) lag = lo;
        if (n && stop - t < 1) t = stop;
        else if (t + lag * k >= stop) n += (uint32_t)put_seg(b, t, 0, SEG_REST), t = stop;
        else n += (uint32_t)put_seg(b, t, best > 0.5 ? best : 0, 0), t += lag * k;
        if (b->failed) return 0;
    }
    put_seg(b, frames, 0, SEG_REST); return n;
}

/* Attacks: where it is suddenly nearly twice as loud as in the 30 ms before, from close to it. */
static uint32_t find_events(const float *pcm, int ch, int frames, int rate, float how, uint32_t *out)
{
    int part = rate / 1000, n = frames / part + 1, gap = rate * 75 / 1000, last = -gap;
    float *top = calloc((size_t)n + 1, sizeof *top), quiet = 0.031f * powf(4, 1 - 2 * how);
    uint32_t count = 0;
    if (!top || how <= 0) { free(top); return 0; }
#define LOUD(i) (ch == 1 ? fabsf(pcm[i]) : fmaxf(fabsf(pcm[2 * (i)]), fabsf(pcm[2 * (i) + 1])))
    for (int i = 0; i < frames; i++) top[i / part] = fmaxf(top[i / part], LOUD(i));
    for (int q = 0; q < n; q++) {
        if (top[q] <= quiet || q * part - last < gap) continue;
        float before = 0;
        for (int j = q > 30 ? q - 30 : 0; j < q; j++) before = fmaxf(before, top[j]);
        for (int i = q * part; i < (q + 1) * part && i < frames; i++) {
            float x = LOUD(i);
            if (x <= quiet || x <= 1.8f * before) continue;
            int at = i - rate / 1000;
            float was = 0;
            for (int j = at - rate / 88; j < at; j++) if (j >= 0) was = fmaxf(was, LOUD(j));
            if (was > 0.55f * x) break;
            if (at < 0) at = 0;
            out[count++] = (uint32_t)at, last = i;
            break;
        }
    }
    free(top);
    return count;
}
/* Where the loudness of many bands goes up at once. */
static uint32_t find_attacks(const uint8_t *const *level, int nband, int n, const float *pcm, int ch, int frames, int rate,
                             float how, uint32_t *out)
{
    uint32_t count = 0;
    float *rise = calloc((size_t)n + 1, sizeof *rise);
    if (!rise || how <= 0) { free(rise); return 0; }
    int quiet = 80, back = rate / 45 / HOP + 1, most = nband / 4 > 2 ? nband / 4 : nband < 2 ? nband : 2;       /* a bass drum is only in a few bands */
    for (int b = 0; b < nband; b++)                                     /* what is 60 dB below the loudest does not count */
        for (int i = 0; i < n; i++) if (level[b][i] - 120 > quiet) quiet = level[b][i] - 120;
    for (int i = 0; i < n; i++) {
        float top[VP_MAX_BANDS] = {0};
        for (int b = 0; b < nband; b++) {
            /* Louder than all of the last 20 ms or so: noise goes up and down by itself. In half dB. */
            int before = quiet;
            for (int j = i > back ? i - back : 0; j < i; j++) before = level[b][j] > before ? level[b][j] : before;
            int d = level[b][i] - before;
            if (d <= 0) continue;
            float v = (float)(d < 60 ? d : 60);
            for (int q = 0; q < most; q++)
                if (v > top[q]) { float t = top[q]; top[q] = v, v = t; }
        }
        for (int q = 0; q < most; q++) rise[i] += top[q] / (float)most;
    }
    int gap = rate / 25 / HOP + 1, last = -gap;
    for (int i = 0; i < n; i++) {
        float mean = 0, top = 1;
        int m = 0;
        for (int j = i - 24; j <= i + 24; j++)
            if (j >= 0 && j < n) mean += rise[j], m++;
        for (int j = i - 2; j <= i + 2; j++)
            if (j >= 0 && j < n && rise[j] > rise[i]) top = 0;
        if (!top || i - last < gap || rise[i] < 1.6f * mean / (float)m + (1 - how) * 24 + 2) continue;
        /* To the sample: the first that is louder than all just before. */
        int from = (i - 1) * HOP, to = (i + 1) * HOP, at = to;
        float before = 1e-4f;
        if (from < 0) from = 0;
        for (int j = from - HOP; j < from; j++)
            for (int c = 0; j >= 0 && c < ch; c++) before = fmaxf(before, fabsf(pcm[j * ch + c]));
        float loud = 0;
        for (int j = from; j < to && j < frames; j++)
            for (int c = 0; c < ch; c++) loud = fmaxf(loud, fabsf(pcm[j * ch + c]));
        float line = before * 1.2f < loud * 0.5f ? fmaxf(before * 1.2f, loud * 0.1f) : loud * 0.5f;
        for (int j = from; j < to && j < frames && at == to; j++)
            for (int c = 0; c < ch; c++)
                if (fabsf(pcm[j * ch + c]) > line) { at = j; break; }
        at -= rate / 700;                                               /* the filters spread it a little to the front */
        if (at < 0) at = 0;
        if (at >= frames || (count && (uint32_t)at <= out[count - 1])) continue;
        out[count++] = (uint32_t)at;
        last = i;
    }
    free(rise);
    return count;
}

/* The periods of a single voice, one Seg each; score: how sure it is that there is one. */
static uint32_t mark(Buf *b, const float *pcm, int ch, int frames, int rate, float *note, volatile int *done, const VpEar *ear, int near_)
{
    int down = rate / 11000 > 1 ? rate / 11000 : 1, len = frames / down;
    float *x = calloc((size_t)len + 1, sizeof *x);
    int lo = rate / down / 900, hi = rate / down / 60, w = rate / down / 90, notes[128] = {0};
    double *v = malloc(sizeof *v * (size_t)(hi + 2)), *e = NULL;
    if (x) {
        for (int i = 0; i < len; i++) {
            for (int j = 0; j < down * ch; j++) x[i] += pcm[(size_t)i * (size_t)down * (size_t)ch + (size_t)j];
            x[i] /= (float)(down * ch);
        }
        e = energy(x, 1, len);
    }
    if (!x || !v || !e) { b->failed = 1; free(x), free(v), free(e); return 0; }
    Sound s = {x, e, 1, len};
    double t = 0, was = 0;
    uint32_t n = 0;
    while (t < frames - 1) {
        int a = (int)(t / down);
        double r, score = 0, best = 0, lag = 0, know = 0; int lo1 = lo, hi1 = hi, hiss = 0;
        if (ear && near_ > 0) { const VpEar *q = &ear[(int)fmin((t + 0.004 * rate) / VP_EAR, near_ - 1)]; hiss = q->hiss; if (q->hz > 0) { know = rate / (double)q->hz / down; lo1 = (int)fmax(lo, know * 0.8), hi1 = (int)fmin(hi, know * 1.25 + 1); } }      /* the note is known: no octave off */
        /* The shortest lag that is nearly as good as the best: twice a period is as alike as one. */
        for (int d = lo1; d <= hi1 && !hiss; d++) {
            v[d] = alike(&s, a, d, know > 2 * w ? (int)know : w, &r);
            if (was > 0 && fabs(d * down - was) < 0.15 * was) v[d] += 0.05;
            if (v[d] > best) best = v[d];
        }
        for (int d = lo1 + 1; d < hi1 && best > (know > 0 ? 0.3 : 0.5); d++)
            if (v[d] > 0.88 * best && v[d] >= v[d - 1] && v[d] >= v[d + 1]) {
                double c = v[d - 1] - 2 * v[d] + v[d + 1];
                lag = d + (c < -1e-9 ? 0.5 * (v[d - 1] - v[d + 1]) / c : 0);
                score = v[d] < 1 ? v[d] : 1;
                break;
            }
        double step = lag > 0 ? lag * down : 0.006 * rate;
        if (lag > 0 && was == 0) {
            /* A note begins: its marks go where each period is loudest. That is the pulse of a voice, and a grain around it
             * keeps its shape best when it is made shorter or longer. */
            double top = 0;
            int at = 0;
            for (int i = 0; i < (int)lag && a + i + 2 < len; i++) {
                double z = x[a + i] * x[a + i] + x[a + i + 1] * x[a + i + 1] + x[a + i + 2] * x[a + i + 2];
                if (z > top) top = z, at = i + 1;
            }
            was = step;
            if (at * down > 1 && t + at * down < frames - 1) {
                if (!n) n += (uint32_t)put_seg(b, t, 0, 0);             /* else the noise before it lasts so much longer */
                t += at * down;
                continue;
            }
        }
        was = lag > 0 ? step : 0;
        if (lag > 0) notes[(int)fmin(fmax(69 + 12 * log2(rate / step / 440) + 0.5, 0), 127)]++;
        n += (uint32_t)put_seg(b, t, score, 0);
        t += step;
        if (done) __atomic_store_n(done, (int)(99 * t / frames), __ATOMIC_RELAXED);
        if (b->failed) break;
    }
    put_seg(b, frames, 0, SEG_REST);
    int most = 0;
    for (int i = 1; i < 128; i++) if (notes[i] > notes[most]) most = i;
    *note = 0;
    if (notes[most]) {                                                  /* the mean of the periods near the usual note */
        const Seg *g = (const Seg *)(const void *)(b->p + b->n - (n + 1) * sizeof(Seg));
        double sum = 0;
        int m = 0;
        for (uint32_t i = 0; i < n; i++) {
            double hz = rate / (seg_at(&g[i + 1]) - seg_at(&g[i]));
            if (g[i].score && fabs(69 + 12 * log2(hz / 440) - most) < 0.7) sum += 1 / hz, m++;
        }
        if (m) *note = (float)(m / sum);
    }
    free(x), free(v), free(e);
    return n;
}

/* All that the threads share while encoding. */
typedef struct {
    const float *pcm;
    int ch, frames, rate, n, margin, steps, count;
    VpSample *h;
    float *x[VP_MAX_BANDS];
    uint8_t *level[VP_MAX_BANDS];
    int16_t *data[VP_MAX_BANDS];
    Buf seg[VP_MAX_BANDS];
    const uint32_t *attack;
    volatile int *done;
    int failed, threads; const VpEar *ear; int near;
} Enc;
static void step_done(Enc *e) { int c = __atomic_add_fetch(&e->count, 1, __ATOMIC_RELAXED); if (e->done) __atomic_store_n(e->done, 99 * c / e->steps, __ATOMIC_RELAXED); }

/* The bands of a stretch of sound: a piece of the spectrum each, and as few samples as that needs. Two sounds go through at once,
 * as the real and the imaginary part: left and right, or two stretches of one channel. */
static void split(int job, void *ud)
{
    Enc *e = ud;
    const VpSample *h = e->h;
    int n = e->n, hop = n - 2 * e->margin, from[2], lane[2];
    float *m = malloc(sizeof *m * (size_t)n * 6);
    if (!m) { e->failed = 1; return; }
    float *re = m, *im = m + n, *a = m + 2 * n, *b = m + 3 * n, *pr = m + 4 * n, *pi = m + 5 * n;
    for (int q = 0; q < 2; q++) {
        from[q] = (e->ch == 2 ? job : 2 * job + q) * hop, lane[q] = e->ch == 2 ? q : 0;
        float *x = q ? im : re;
        for (int i = 0; i < n; i++) {
            int at = from[q] - e->margin + i;
            x[i] = at >= 0 && at < e->frames ? e->pcm[at * e->ch + lane[q]] : 0;
        }
    }
    fft(re, im, a, b, n);
    for (int i = 0; i < h->nband; i++) {
        const Band *band = &h->band[i];
        int k = n >> band->shift;
        memset(pr, 0, sizeof *pr * (size_t)k), memset(pi, 0, sizeof *pi * (size_t)k);
        int j0 = i ? (int)(band->low * n / e->rate) : 0, j1 = (int)(band->high * n / e->rate) + 1;
        for (int j = j0; j <= j1 && j <= k / 2; j++) {
            float w = (float)weight(h->band, h->nband, i, (double)j * e->rate / n) / (float)n;
            pr[j] = re[j] * w, pi[j] = im[j] * w;
            if (j && j < k / 2) pr[k - j] = re[n - j] * w, pi[k - j] = im[n - j] * w;
        }
        fft(pi, pr, a, b, k);
        for (int q = 0; q < 2; q++) {
            const float *y = q ? pi : pr;
            int at = from[q] >> band->shift, to = (from[q] + hop) >> band->shift;
            for (int j = at; j < to && j < band->len; j++) e->x[i][j * e->ch + lane[q]] = y[j - at + (e->margin >> band->shift)];
        }
    }
    free(m);
    step_done(e);
}

static void levels(int i, void *ud)
{
    Enc *e = ud;
    VpSample *h = e->h;
    Band *band = &h->band[i];
    size_t n = (size_t)band->len * (size_t)e->ch;
    const float *x = e->x[i];
    float top = 1e-9f;
    for (size_t j = 0; j < n; j++) top = fmaxf(top, fabsf(x[j]));
    band->scale = top / 32000;
    float k = 1 / band->scale;
    for (size_t j = 0; j < n; j++) e->data[i][j] = (int16_t)(x[j] * k + (x[j] < 0 ? -0.5f : 0.5f));
    for (int j = 0; j < h->nlevel; j++) {
        int from = (j * HOP) >> band->shift, to = ((j + 1) * HOP + (1 << band->shift) - 1) >> band->shift;
        double sum = 1e-12, m = 1;
        for (int q = from; q < to && q < band->len; q++, m++)
            for (int c = 0; c < e->ch; c++) sum += x[q * e->ch + c] * x[q * e->ch + c];
        double db = 10 * log10(sum / m / e->ch);
        e->level[i][j] = (uint8_t)fmin(fmax(2 * (db + 120), 0), 255);
    }
    step_done(e);
}

static void pieces(int i, void *ud)
{
    Enc *e = ud;
    Band *band = &e->h->band[i];
    float *x = e->x[i];
    double *sum = energy(x, e->ch, band->len);
    if (!sum) { e->failed = 1; return; }
    Sound s = {x, sum, e->ch, band->len};
    band->nseg = e->h->grainy ? cut_grainy(&e->seg[i], &s, 1 << band->shift, band, e->frames, e->rate, e->attack, (int)e->h->nattack) : cut(&e->seg[i], &s, 1 << band->shift, band, e->frames, e->rate, e->attack, (int)e->h->nattack, e->ear, e->near);
    if (e->seg[i].failed) e->failed = 1;
    free(sum);
    free(e->x[i]), e->x[i] = NULL;
    step_done(e);
}

VpSample *vp_encode(const float *pcm, int frames, int channels, int rate, const VpEncode *how)
{
    VpEncode e = how ? *how : (VpEncode){.attacks = -1};
    if (!pcm || frames < 64 || frames > 1 << 26 || channels < 1 || channels > 2 || rate < 8000 || rate > 200000 || e.type > VP_LITE) return NULL;
    if (e.per_octave < 1) e.per_octave = 4;
    if (e.per_octave > 4) e.per_octave = 4;
    int threads = e.threads < 1 ? 1 : e.threads > 8 ? 8 : e.threads;
    if (!(e.lowest >= 30)) e.lowest = 80;
    if (e.lowest > 1000) e.lowest = 1000;
    if (!(e.attacks >= 0)) e.attacks = 0.5f;
    if (e.grainy) e.per_octave = 1, e.lowest = 250;
    make_tables();

    Buf b = {0};
    VpSample h = {.type = e.type, .grainy = e.grainy != 0, .channels = channels, .rate = rate, .frames = frames};
    put(&b, NULL, sizeof h);
    int ch = channels, half = rate / 2;
    Enc x = {.pcm = pcm, .ch = ch, .frames = frames, .rate = rate, .h = &h, .done = e.done, .threads = threads, .ear = how ? how->ear : NULL, .near = how ? how->near_ : 0};
    uint32_t *attack = malloc(sizeof *attack * (size_t)(frames / HOP + 2));
    if (!attack) b.failed = 1;
    if (h.type == VP_SOLO || h.type == VP_LITE) {
        Band *band = &h.band[h.nband++];
        *band = (Band){.mid = h.type == VP_SOLO ? 1000 : 100, .low = 0, .high = (float)half, .len = frames};
        size_t n = (size_t)frames * (size_t)ch;
        float top = 1e-9f;
        for (size_t i = 0; i < n; i++) top = fmaxf(top, fabsf(pcm[i]));
        band->scale = top / 32000;
        band->data = put(&b, NULL, n * 2);
        if (!b.failed) {
            int16_t *d = (int16_t *)(void *)(b.p + band->data);
            for (size_t i = 0; i < n; i++) d[i] = (int16_t)lrintf(pcm[i] / band->scale);
        }
        h.nattack = b.failed ? 0 : find_events(pcm, ch, frames, rate, e.attacks, attack);
        h.attack = put(&b, attack, sizeof *attack * h.nattack);
        if (h.type == VP_LITE) {
            h.nlevel = frames / HOP + 1;
            band->level = put(&b, NULL, (size_t)h.nlevel);
        }
        band->seg = (uint32_t)((b.n + 7) & ~(size_t)7);
        if (b.failed) {
        } else if (h.type == VP_SOLO) {
            band->nseg = mark(&b, pcm, ch, frames, rate, &h.note, e.done, how ? how->ear : NULL, how ? how->near_ : 0);
        } else {
            /* Pieces of 40 ms, whatever is in them, but none over an attack. */
            double t = 0;
            for (uint32_t a = 0; t < frames;) {
                while (a < h.nattack && attack[a] < t) a++;
                double stop = a < h.nattack ? (double)attack[a] : frames, d = 0.04 * rate;
                int hit = a < h.nattack && t == attack[a];
                if (hit) stop = a + 1 < h.nattack ? (double)attack[a + 1] : frames, a++;
                int rest = stop - t < 1.2 * d;
                band->nseg += (uint32_t)put_seg(&b, t, rest || hit ? 0 : 0.6, hit ? SEG_ATTACK : rest ? SEG_REST : 0);
                t = rest ? stop : t + (hit ? 0.5 * d : d);
                if (b.failed) break;
            }
            put_seg(&b, frames, 0, SEG_REST);
        }
    } else {
        double f = e.lowest, step = pow(2, 1.0 / e.per_octave);
        while (h.nband < VP_MAX_BANDS && f < 0.8 * half) h.band[h.nband++].mid = (float)f, f *= step;
        for (int i = 0; i < h.nband; i++) {
            Band *band = &h.band[i];
            band->low = i ? h.band[i - 1].mid : 0;
            band->high = i < h.nband - 1 ? h.band[i + 1].mid : (float)half;
            while (band->shift < 8 && band->high < 0.3 * (rate >> (band->shift + 1))) band->shift++;
            band->len = (frames >> band->shift) + 1;
        }
        {
            h.nlevel = frames / HOP + 1;
            for (int i = 0; i < h.nband; i++) {
                size_t n = (size_t)h.band[i].len * (size_t)ch;
                h.band[i].data = put(&b, NULL, n * 2), h.band[i].level = put(&b, NULL, (size_t)h.nlevel);
                x.x[i] = calloc(n, sizeof(float));
                if (!x.x[i]) b.failed = 1;
            }
            x.n = rate <= 60000 ? 32768 : 65536, x.margin = x.n / 4;
            int stretches = frames / (x.n / 2) + 1, jobs = ch == 2 ? stretches : (stretches + 1) / 2;
            x.steps = jobs + 2 * h.nband;
            if (!b.failed) {
                for (int i = 0; i < h.nband; i++) x.data[i] = (int16_t *)(void *)(b.p + h.band[i].data), x.level[i] = (uint8_t *)b.p + h.band[i].level;
                each(jobs, threads, split, &x);
                each(h.nband, threads, levels, &x);
                h.nattack = find_attacks((const uint8_t *const *)x.level, h.nband, h.nlevel, pcm, ch, frames, rate, e.attacks, attack);
                x.attack = attack;
                each(h.nband, threads, pieces, &x);
                h.attack = put(&b, attack, sizeof *attack * h.nattack);
            }
            for (int i = 0; i < h.nband; i++) {
                if (!b.failed && !x.failed) h.band[i].seg = put(&b, x.seg[i].p, x.seg[i].n);
                free(x.seg[i].p), free(x.x[i]);
            }
        }
    }
    free(attack);
    if (b.failed || x.failed) { free(b.p); return NULL; }
    h.bytes = (uint32_t)b.n;
    memcpy(b.p, &h, sizeof h);
    if (e.done) __atomic_store_n(e.done, 100, __ATOMIC_RELAXED);
    return (VpSample *)(void *)b.p;
}

void vp_free(VpSample *s) { free(s); }
int vp_type(const VpSample *s) { return s->type; }
int vp_frames(const VpSample *s) { return s->frames; }
int vp_bands(const VpSample *s) { return s->nband; }
float vp_note(const VpSample *s) { return s->note; }
int vp_attacks(const VpSample *s, const uint32_t **at)
{
    if (at) *at = s->nattack ? at_offset(s, s->attack) : NULL;
    return (int)s->nattack;
}
/* ---- playing --------------------------------------------------------------------------------------------------- */

/* A band is read at the output's rate halved `lvl` times, the more the lower it is. From the lowest level up, each is doubled
 * and the next one added. A doubling is late by 9 frames of the rate it makes; all of them until the output by LATE. So the lower
 * bands are read that much ahead, and all come out together. */
#define LATE(k) (9 * ((1 << (k)) - 1))
#define PRIME 5             /* blocks to fill the filters with: more than LATE of the lowest */
#define LEAD 96             /* frames: how long before an attack a band goes to where it is */

/* y += x at twice the rate. x: n frames, y: 2 n; old: the last 9 of before. */
static void up2(float *restrict old, const float *restrict x, float *restrict y, int n)
{
    static const float c[5] = {0.61959107f, -0.16557091f, 0.06227968f, -0.02037730f, 0.00437550f};
    float t[9 + VP_BLOCK / 2];
    memcpy(t, old, 9 * sizeof *t), memcpy(t + 9, x, (size_t)n * sizeof *t);
    for (int i = 0; i < n; i++) {
        y[2 * i] += c[0] * (t[i + 4] + t[i + 5]) + c[1] * (t[i + 3] + t[i + 6]) + c[2] * (t[i + 2] + t[i + 7]) + c[3] * (t[i + 1] + t[i + 8]) + c[4] * (t[i] + t[i + 9]);
        y[2 * i + 1] += t[i + 5];
    }
    memcpy(old, t + n, 9 * sizeof *t);
}

/* The piece that frame t is in. */
static int find_seg(const Seg *g, int n, double t)
{
    int lo = 0, hi = n - 1;
    while (lo < hi) {
        int m = (lo + hi + 1) / 2;
        if (seg_at(&g[m]) <= t) lo = m;
        else hi = m - 1;
    }
    return lo;
}

/* The number of attacks up to frame t. */
static int attacks_to(const VpSample *s, double t)
{
    const uint32_t *a = s->nattack ? at_offset(s, s->attack) : NULL;
    int lo = 0, hi = (int)s->nattack;
    while (lo < hi) {
        int m = (lo + hi) / 2;
        if (a[m] <= t) lo = m + 1;
        else hi = m;
    }
    return lo;
}

/* The part that is played: frames from *a to *b. */
static void part(const VpVoice *v, double *a, double *b)
{
    double n = v->s->frames, from = v->set.from > 0 ? v->set.from * n : 0, to = v->set.to > 0 && v->set.to < 1 ? v->set.to * n : n, least = 0.005 * v->s->rate;
    if (least > n) least = n;
    if (!(from <= n - least)) from = n - least;
    if (to < from + least) to = from + least;
    *a = from, *b = to;
}
static double fold(double t, double a, double b)
{
    if (t >= a && t < b) return t;
    t = fmod(t - a, b - a);
    return a + (t < 0 ? t + b - a : t);
}

void vp_seek(VpVoice *v, double to)
{
    const VpSample *s = v->s;
    if (!s) return;
    v->at = to < 0 ? 0 : to > s->frames - 1 ? s->frames - 1 : to;
    v->prime = 1, v->ngrain = 0, v->next = 0, v->gone = 0;
}

void vp_start(VpVoice *v, const VpSample *s, int rate, double from)
{
    memset(v, 0, sizeof *v);
    v->s = s;
    v->rate = rate > 0 ? rate : 48000;
    v->set.time = v->set.gain = 1;
    v->set.follow = s && s->type != VP_SOLO;
    v->set.rough = s && s->grainy;
    v->playing = s != NULL;
    v->dir = v->seed = 1;
    v->level = v->formed = -1;
    v->step = 0;
    for (int i = 0; i < VP_MAX_BANDS; i++) v->b[i].gain = -1;
    vp_seek(v, from);
}

/* What a voice needs to know about this block. */
typedef struct {
    double step, was, speed;    /* frames of the sample for one of the output: reading, reading so far, and time */
    double from, to;            /* the part */
    double pitch, formant;
    int wrap;                   /* the part goes round */
} Now;

/* Where a time is in the part that goes round. Before the first time round, a voice that began outside of it plays its way in. */
static double loop_time(const VpVoice *v, const Now *w, double t)
{
    if (!w->wrap || (!v->gone && (w->speed > 0 ? t < w->to : w->speed < 0 ? t >= w->from : 1))) return t < 0 ? 0 : t;
    return fold(t, w->from, w->to);
}

/* Lets band i go on from `to`, in the piece seg, with a fade from where it is. most: frames of the output. */
static void jump(VpVoice *v, int i, double to, int seg, float score, double pitch, double most)
{
    const Band *band = &v->s->band[i];
    double len = 2.0 * v->rate / (band->mid * pitch);                   /* two cycles as they are heard */
    double lo = 0.002 * v->rate, hi = 0.02 * v->rate;
    len = len < lo ? lo : len > hi ? hi : len;
    if (len > most) len = most;
    len *= 1 - v->set.rough;
    v->b[i].old = v->b[i].pos;
    v->b[i].pos = to;
    v->b[i].seg = seg;
    v->b[i].rho = score > 0 ? score : 0;
    v->b[i].fade = len > 1 ? 1 : 0;
    v->b[i].step = len > 1 ? (float)(1 / len) : 0;
}

/* Band i is at the end of its piece, and time is at t: on, back to its start, or past the next one? */
static void decide(VpVoice *v, int i, double t, const Now *w)
{
    const VpSample *s = v->s;
    const Band *band = &s->band[i];
    const Seg *g = at_offset(s, band->seg);
    int n = (int)band->nseg, seg = v->b[i].seg, next = seg + 1;
    double end = seg_at(&g[next]), len = end - seg_at(&g[seg]), over = v->b[i].pos - end, half = len / 2 / w->step;
    if (next >= n) {                                                    /* the sample's end */
        if (t < end - 0.5 * len && !(g[seg].flags & SEG_REST)) jump(v, i, end - len + over, seg, g[seg].score / 255.0f, w->pitch, half);
        else if (t < end - 0.06 * s->rate - len) { int to = find_seg(g, n, t); jump(v, i, seg_at(&g[to]) + over, to, 0, w->pitch, 1e9); }
        else v->b[i].seg = n - 1;
        return;
    }
    double err = t - end, far = 0.06 * s->rate + len;
    /* Near its time a band waits for a piece that fits well; the further off it is, the less will do. */
    float need = 255 * (0.97f * (1 - (float)(fabs(err) / far)) + v->set.strict * (float)(fabs(err) / far));
    int behind = err < -0.5 * len && (g[seg].score >= need || err < -far);
    if (g[next].flags & SEG_ATTACK || (g[next].flags & SEG_REST && next + 1 < n)) {
        /* An attack is next, and it comes when it is time for it and not before. Too late is no harm: see render_bands. */
        double at = seg_at(&g[next + !(g[next].flags & SEG_ATTACK)]);
        behind = t + (at - end) / w->step * w->speed < at - 0.0005 * s->rate;
    }
    if (g[seg].flags == 0 && behind) {
        /* Back to where the piece began, or if time is further back still, to the piece it is in: all of them begin
         * at the same point of the wave. */
        int to = err < -1.5 * len ? find_seg(g, n, t < 0 ? 0 : t) : seg;
        jump(v, i, seg_at(&g[to]) + over, to, g[seg].score / 255.0f, w->pitch, half);
        return;
    }
    if (fabs(err) > 4 * far) {                                          /* somewhere else */
        int to = find_seg(g, n, t);
        jump(v, i, seg_at(&g[to]) + over, to, 0, w->pitch, 1e9);
        return;
    }
    double gone = 0;
    float score = 1;
    int to = next;
    while (to + 1 < n && g[to].flags == 0) {                            /* leave out as many as time is ahead */
        double l = seg_at(&g[to + 1]) - seg_at(&g[to]);
        if (err - gone < 0.5 * l || (g[to].score < need && err - gone < far)) break;
        if (g[to].score / 255.0f < score) score = g[to].score / 255.0f;
        gone += l, to++;
    }
    if (to != next) jump(v, i, v->b[i].pos + gone, to, score, w->pitch, half);
    else v->b[i].seg = next;
}

/* The outline over the bands, in dB, at the place `at` (0: the lowest). A narrow band has one overtone or none, and that is not the outline: it goes over
 * what is round each, half an octave to either side. */
#ifndef OVER
#define OVER 0.5f
#endif
static void outline(const VpSample *s, int j, float *o)
{
    float p[VP_MAX_BANDS]; const float a = s->nband > 1 ? log2f(s->band[1].mid / s->band[0].mid) : 1; const int w = (int)(OVER / a + 0.01f);
    for (int b = 0; b < s->nband; b++) { const float x = from_db(((const uint8_t *)at_offset(s, s->band[b].level))[j] * 0.5f - 120); p[b] = x * x; }
    for (int b = 0; b < s->nband; b++) { float e = 0, c = 0; for (int q = b - w; q <= b + w; q++) if (q >= 0 && q < s->nband) { const float z = 1 - fabsf((float)(q - b)) / (float)(w + 1); e += z * p[q], c += z; } o[b] = 10 * log10f(e / c + 1e-12f) + 120; }
}
static float envelope(const VpSample *s, const float *o, float at)
{
    if (at <= 0) return o[0];
    if (at >= (float)(s->nband - 1)) return o[s->nband - 1] - 6 * (at - (float)(s->nband - 1));
    const int b = (int)at; const float f = at - (float)b; return (1 - f) * o[b] + f * o[b + 1];
}

/* v->form: what each band is to be changed by so that formants move by `move` bands. Each gets the level that the sound had where
 * the band is now, and altogether it is as loud as before. */
static void forms(VpVoice *v, float move, int j)
{
    const VpSample *s = v->s;
    if (j < 0) j = 0;
    if (j >= s->nlevel) j = s->nlevel - 1;
    if (move == v->formed && j == v->formed_at) return;
    v->formed = move, v->formed_at = j;
    float was = 1e-12f, is = 1e-12f, o[VP_MAX_BANDS];
    outline(s, j, o);
    for (int i = 0; i < s->nband; i++) {
        float here = envelope(s, o, (float)i), db = envelope(s, o, (float)i + move) - here, a = from_db(((const uint8_t *)at_offset(s, s->band[i].level))[j] * 0.5f - 120);
        v->form[i] = from_db(db < -24 ? -24 : db > 18 ? 18 : db);
        was += a * a, is += a * a * v->form[i] * v->form[i];
    }
    float even = sqrtf(was / is);
    for (int i = 0; i < s->nband; i++) v->form[i] *= even;
}
static float moved(const VpSample *s, const Now *w)
{
    return s->nband > 1 ? (float)(log2(w->pitch / w->formant) / log2(s->band[1].mid / s->band[0].mid)) : 0;
}

static int level_of(const VpVoice *v, int i, double pitch, int now)
{
    double x = v->s->band[i].high * pitch / v->rate;                    /* up to 0.3 is good */
    int k = 0;
    while (k < VP_LEVELS - 1 && x * (2 << k) < 0.3) k++;
    if (now >= 0 && k == now + 1 && x * (1 << k) > 0.27) k = now;       /* not back and forth */
    return k;
}

/* n frames of band i at level k, from pos on, with a gain from a, da more for each: added. */
static void add_run(const VpSample *s, const Band *band, double pos, double step, int n, float a, float da, float *l, float *r)
{
    float x[VP_BLOCK + 4], y[VP_BLOCK + 4];
    double k = 1.0 / (1 << band->shift);
    read_run(at_offset(s, band->data), band->len, s->channels, pos * k, step * k, n, x, y);
    for (int q = 0; q < n; q++) l[q] += x[q] * (a + da * (float)q);
    if (s->channels == 2) for (int q = 0; q < n; q++) r[q] += y[q] * (a + da * (float)q);
}

static void render_bands(VpVoice *v, const Now *w, float *l, float *r)
{
    const VpSample *s = v->s;
    int ch = s->channels, prime = v->prime;
    float acc[VP_LEVELS][2][VP_BLOCK];
    float move = moved(s, w);
    if (move != 0) forms(v, move, (int)(v->at / HOP));
    const uint32_t *hit = s->nattack ? at_offset(s, s->attack) : NULL;
    double middle = (w->from + w->to) / 2;
    if (prime) {
        memset(v->up, 0, sizeof v->up), memset(v->quiet, 0, sizeof v->quiet);
        for (int i = 0; i < s->nband; i++) {
            int k = v->b[i].lvl = level_of(v, i, w->pitch, -1);
            v->b[i].pos = v->at + (LATE(k) - PRIME * VP_BLOCK) * w->step;
            v->b[i].fade = 0, v->b[i].round = 0;
        }
    }
    for (int block = prime ? -PRIME : 0; block <= 0; block++) {
        int deep = 0;
        for (int k = 0; k < VP_LEVELS; k++) for (int c = 0; c < ch; c++) memset(acc[k][c], 0, sizeof(float) * (VP_BLOCK >> k));
        for (int i = 0; i < s->nband; i++) {
            const Band *band = &s->band[i];
            const Seg *g = at_offset(s, band->seg);
            int k = v->b[i].lvl, m = VP_BLOCK >> k, last = (int)band->nseg - 1;
            double tune = v->set.spread != 0 && s->nband > 1 ? exp2(v->set.spread * i / (s->nband - 1) / 12) : 1;
            double step = w->step * tune, change = w->step - w->was, st;
            float gain = (1 + v->set.band[i]) * band->scale;
            if (move != 0) gain *= v->form[i];
            /* What would be above the output's highest frequency is left out. */
            double top = band->high * w->pitch / (0.5 * v->rate), low = band->low * w->pitch / (0.5 * v->rate);
            if (top > 1.02) gain *= low >= 0.9 ? 0 : (float)((1 - low) / (top - low));
            if (!(gain > 0)) gain = 0;
            float was = v->b[i].gain < 0 ? gain : v->b[i].gain, a = was, da = (gain - was) / (float)m;
            if (block < 0) {
                /* What sounded before: straight on. */
                if (k && gain > 0) add_run(s, band, v->b[i].pos, step * (1 << k), m, gain, 0, acc[k][0], acc[k][1]), deep = k > deep ? k : deep;
                v->b[i].pos += step * VP_BLOCK;
                continue;
            }
            v->b[i].gain = gain;
            if (prime) v->b[i].seg = find_seg(g, last + 1, v->b[i].pos), v->b[i].attack = -1;
            else {
                int to = level_of(v, i, w->pitch, k);
                if (to != k) {                                          /* one block of both */
                    if (was > 0) add_run(s, band, v->b[i].pos, step * (1 << k), m, was, -was / (float)m, acc[k][0], acc[k][1]);
                    deep = k > deep ? k : deep;
                    double on = (LATE(to) - LATE(k)) * step;
                    v->b[i].pos += on, v->b[i].old += on;
                    v->b[i].lvl = k = to, m = VP_BLOCK >> k;
                    a = 0, da = gain / (float)m;
                }
            }
            deep = k > deep ? k : deep;
            /* The band's time now, and where it is if that has just gone round before the output's does. */
            double t = v->at + LATE(k) * w->speed;
            if (v->set.smear != 0 && s->nband > 1) t -= v->set.smear * s->rate * i / (s->nband - 1);
            t = loop_time(v, w, t);
            if (v->b[i].round && t < middle) v->b[i].round = 0;
            if (v->b[i].round) t -= w->to - w->from;
            if (v->b[i].attack < 0 || w->speed <= 0 || v->b[i].attack > (int)s->nattack) v->b[i].attack = attacks_to(s, t);
            /* An attack, or the way back to the start of the part, comes soon: all bands go to where it is at once, a little before
             * it, so that they are there on time. */
            double ahead = t + (VP_BLOCK + LEAD) * w->speed, to = -1, at = 0;
            int now = v->b[i].attack;
            if (w->speed > 0 && w->wrap && !v->b[i].round && ahead >= w->to && t < w->to) {
                at = w->to, to = w->from, v->b[i].round = 1;
                v->b[i].attack = attacks_to(s, w->from);
            } else if (w->speed > 0 && now < (int)s->nattack && ahead >= hit[now]) {
                while (now + 1 < (int)s->nattack && ahead >= hit[now + 1]) now++;
                v->b[i].attack = now + 1;
                if (hit[now] < w->to && hit[now] >= t && (v->b[i].pos < hit[now] || v->b[i].round)) at = to = hit[now];
            }
            if (to >= 0) {
                double lead = (at - t) / w->speed, place = to - lead * step;
                if (fabs(place - v->b[i].pos) > 1) jump(v, i, place, find_seg(g, last + 1, place), 0, w->pitch, fmax(fmin(lead, LEAD), 24));
                if (v->b[i].round) t -= at == w->to ? w->to - w->from : 0;
            }
            /* The place moves with the step, as what comes out was read LATE before. */
            st = step * (1 << k) + LATE(k) * change * tune / m;
            float fall = v->b[i].step * (float)(1 << k);
            for (int q = 0; q < m;) {
                double left = seg_at(&g[v->b[i].seg + 1]) - v->b[i].pos;
                int c = m - q;
                if (left < c * st && !(v->b[i].seg == last && left <= 0)) c = left <= 0 ? 1 : (int)(left / st) + 1;
                if (c > m - q) c = m - q;
                if (v->b[i].fade > 0) {
                    fall = v->b[i].step * (float)(1 << k);
                    int f = (int)(v->b[i].fade / fall) + 1;
                    if (f < c) c = f;
                }
                if (a > 0 || da > 0) {
                    if (v->b[i].fade > 0) {
                        float x[2][VP_BLOCK + 4], y[2][VP_BLOCK + 4], rho = 2 * (1 - v->b[i].rho), z = 1.0f / (float)(1 << band->shift);
                        const int16_t *d = at_offset(s, band->data);
                        read_run(d, band->len, ch, v->b[i].pos * z, st * z, c, x[0], x[1]);
                        read_run(d, band->len, ch, v->b[i].old * z, st * z, c, y[0], y[1]);
                        for (int j = 0; j < ch; j++) {
                            float *o = acc[k][j] + q, f0 = v->b[i].fade;
                            for (int p = 0; p < c; p++) {
                                /* As loud as before, whether the two are alike or not: 1 / sqrt(1 - u), nearly. */
                                float f = f0 - fall * (float)p, e = 1 - f, u = f * e * rho, even = 1 + u * (0.5f + u * (0.33f + u * 0.62f));
                                o[p] += (x[j][p] * e + y[j][p] * f) * even * (a + da * (float)(q + p));
                            }
                        }
                    } else {
                        add_run(s, band, v->b[i].pos, st, c, a + da * (float)q, da, acc[k][0] + q, acc[k][1] + q);
                    }
                }
                if (v->b[i].fade > 0) v->b[i].old += c * st, v->b[i].fade -= (float)c * fall;
                v->b[i].pos += c * st;
                q += c;
                if (v->b[i].pos >= seg_at(&g[v->b[i].seg + 1])) decide(v, i, t + (q << k) * w->speed, w);
            }
        }
        for (int k = VP_LEVELS - 1; k > 0; k--) {
            /* A level that has had nothing for 9 frames of its own is silent. */
            v->quiet[k] = deep >= k ? 0 : v->quiet[k] + (VP_BLOCK >> k);
            if (v->quiet[k] <= 9 + (VP_BLOCK >> k)) deep = deep > k - 1 ? deep : k - 1;
            else continue;
            for (int c = 0; c < ch; c++) up2(v->up[k][c], acc[k][c], acc[k - 1][c], VP_BLOCK >> k);
        }
    }
    memcpy(l, acc[0][0], sizeof(float) * VP_BLOCK), memcpy(r, acc[0][ch - 1], sizeof(float) * VP_BLOCK);
}

static float random1(VpVoice *v) { v->seed = v->seed * 1103515245u + 12345u; return (float)((v->seed >> 16) & 0x7fff) / 16384 - 1; }

static void add_grain(VpVoice *v, double pos, double step, double late, double length, float gain)
{
    if (v->ngrain >= VP_GRAINS || late >= length) return;
    float rise = (float)(1 / length);
    v->g[v->ngrain].pos = pos + late * step, v->g[v->ngrain].step = step;
    v->g[v->ngrain].phase = (float)late * rise, v->g[v->ngrain].rise = rise;
    v->g[v->ngrain++].gain = gain;
}

static void render_solo(VpVoice *v, const Now *w, float *l, float *r)
{
    const VpSample *s = v->s;
    const Band *band = &s->band[0];
    const Seg *g = at_offset(s, band->seg);
    const int16_t *d = at_offset(s, band->data);
    double ratio = (double)s->rate / v->rate;
    int ch = s->channels, last = (int)band->nseg - 1;
    float x[2][VP_BLOCK + 4] = {{0}}, y[2][VP_BLOCK + 4], sum[VP_BLOCK] = {0};
    /* The grains that begin in this block: two periods around the mark that is nearest to time. */
    int first[VP_GRAINS + 1] = {0}, began = v->ngrain;
    if (v->prime) {                                                     /* those that would have begun before are there too */
        int m = find_seg(g, last + 1, v->at);
        v->next = -2.5 * (seg_at(&g[m + 1]) - seg_at(&g[m])) / ratio / w->formant;
    }
    for (; v->next < VP_BLOCK;) {
        int q = v->next < 0 ? 0 : (int)ceil(v->next);
        double t = v->at + v->next * w->speed, late = q - v->next;
        int before = t < 0 && v->next < 0 && w->speed > 0;
        t = loop_time(v, w, t);
        int m = find_seg(g, last + 1, t), voiced = g[m].score > 0;
        double from = seg_at(&g[m]), period = fmax(seg_at(&g[m + 1]) - from, 0.001 * s->rate), len = 2 * period / ratio / w->formant;
        if (!voiced) len = 2 * period / ratio; /* an s, or breath: its own character, whatever the note's is */
        double off = v->set.rough > 0 ? v->set.rough * 0.4 * period * random1(v) : 0, grain = ratio * (voiced ? w->formant : 1);
        int was = v->ngrain;
        if (before) {
        } else if (!voiced) {
            /* What has no pitch is noise: repeated at one place it would get one, so the place changes a little. */
            static const float place[4] = {0, 0.37f, -0.29f, 0.17f};
            if (t - from > period / 2 && m < last) from += period;
            add_grain(v, from + (place[v->count++ & 3] - 1) * period + off, grain, late, len, 1);
        } else {
            /* Between two marks: some of both, so that slow time does not go in steps. */
            float f = (float)((t - from) / period);
            if (m == last || !g[m + 1].score || fabs(w->speed) > 0.9 * ratio) f = f > 0.5f && m < last ? 1 : 0;
            if (f < 0.95f) add_grain(v, from - period + off, grain, late, len, f < 0.05f ? 1 : 1 - f);
            if (f > 0.05f) add_grain(v, from + off, grain, late, len, f > 0.95f ? 1 : f);
        }
        for (; was < v->ngrain; was++) first[was] = q;
        v->next += voiced && v->set.robot > 0 ? fmax(v->rate / (v->set.robot * w->pitch), 8) : period / ratio / (voiced ? w->pitch : 1);
    }
    v->next -= VP_BLOCK;
    for (int i = 0; i < v->ngrain; i++) {
        int q0 = i < began ? 0 : first[i], n = (int)((1 - v->g[i].phase) / v->g[i].rise) + 1;
        if (n > VP_BLOCK - q0) n = VP_BLOCK - q0;
        if (n > 0) {
            read_run(d, band->len, ch, v->g[i].pos, v->g[i].step, n, y[0], y[1]);
            float p0 = 2 * v->g[i].phase - 1, dp = 2 * v->g[i].rise, a = v->g[i].gain;
            for (int q = 0; q < n; q++) {
                /* a raised cosine: (1 - p^2)(1 - 0.2288 p^2) is a cosine's top, nearly */
                float p = p0 + dp * (float)q, z = 1 - p * p;
                z = z > 0 ? z * (1 - 0.2288f * p * p) : 0;
                y[0][q] *= z *= z * a, y[1][q] *= ch == 2 ? z : 0;
                sum[q0 + q] += z;
            }
            for (int c = 0; c < ch; c++) for (int q = 0; q < n; q++) x[c][q0 + q] += y[c][q];
            v->g[i].pos += n * v->g[i].step, v->g[i].phase += (float)n * v->g[i].rise;
        }
    }
    for (int i = 0; i < v->ngrain; i++)
        if (v->g[i].phase >= 1) v->g[i--] = v->g[--v->ngrain];
    for (int q = 0; q < VP_BLOCK; q++) {
        float a = band->scale / (sum[q] > 1 ? sum[q] : 1);
        l[q] = x[0][q] * a, r[q] = x[ch - 1][q] * a;
    }
}

static void make_block(VpVoice *v)
{
    const VpSample *s = v->s;
    float semi = v->set.pitch < -48 ? -48 : v->set.pitch > 48 ? 48 : v->set.pitch;
    float form = v->set.formant + v->set.follow * semi;
    form = form < -36 ? -36 : form > 36 ? 36 : form;
    double ratio = (double)s->rate / v->rate, want = exp2(semi / 12) * ratio;
    Now w = {.was = v->step, .formant = exp2(form / 12), .wrap = v->set.loop == 1};
    /* Pitch gets to a new place in a few blocks. */
    v->step = v->prime || fabs(want - v->step) < 1e-4 * want ? want : v->step + 0.4 * (want - v->step);
    if (v->prime) w.was = v->step;
    w.step = v->step, w.pitch = v->step / ratio;
    part(v, &w.from, &w.to);
    if (v->set.loop != 2) v->dir = 1;
    if (!w.wrap || v->at < w.from || v->at >= w.to) v->gone = 0;
    w.speed = (v->set.time < -16 ? -16 : v->set.time > 16 ? 16 : v->set.time) * ratio * v->dir;
    if (s->type == VP_SOLO) render_solo(v, &w, v->buf[0], v->buf[1]);
    else render_bands(v, &w, v->buf[0], v->buf[1]);
    v->prime = 0;
    float a = v->level < 0 ? v->set.gain : v->level, da = (v->set.gain - a) / VP_BLOCK;
    for (int i = 0; i < VP_BLOCK; i++) v->buf[0][i] *= a + da * (float)(i + 1), v->buf[1][i] *= a + da * (float)(i + 1);
    v->level = v->set.gain;
    v->have = VP_BLOCK;
    v->at += VP_BLOCK * w.speed;
    if (v->set.loop == 1) {
        double at = loop_time(v, &w, v->at);
        v->gone |= at != v->at, v->at = at;
    } else if (v->set.loop == 2) {
        if (v->at >= w.to && w.speed > 0) v->dir = -v->dir, v->at = fmax(2 * w.to - v->at, w.from);
        else if (v->at < w.from && w.speed < 0) v->dir = -v->dir, v->at = fmin(2 * w.from - v->at, w.to - 1);
    } else if ((v->at >= w.to && w.speed > 0) || (v->at < w.from && w.speed < 0)) {
        v->playing = 0;
    }
}

int vp_render(VpVoice *v, float *l, float *r, int n)
{
    if (!v->s) return 0;
    while (n > 0) {
        if (!v->have) {
            if (!v->playing) break;
            make_block(v);
        }
        int m = n < v->have ? n : v->have;
        const float *x = v->buf[0] + VP_BLOCK - v->have, *y = v->buf[1] + VP_BLOCK - v->have;
        if (r) for (int i = 0; i < m; i++) l[i] += x[i], r[i] += y[i];
        else for (int i = 0; i < m; i++) l[i] += 0.5f * (x[i] + y[i]);
        v->have -= m;
        l += m, n -= m;
        if (r) r += m;
    }
    return v->playing || v->have;
}
