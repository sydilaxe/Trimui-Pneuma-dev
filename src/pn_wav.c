/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "pn_wav.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static void put(uint8_t *p, uint32_t v, int n) { for (int i = 0; i < n; i++) p[i] = v >> 8 * i; }
static uint32_t get(const uint8_t *p, int n) { uint32_t v = 0; for (int i = 0; i < n; i++) v |= (uint32_t)p[i] << 8 * i; return v; }
int wav_write(const char *path, const float *x, int n)
{
    char tmp[300]; if (snprintf(tmp, sizeof tmp, "%s.new", path) >= (int)sizeof tmp) return 0;
    uint8_t *b = malloc(44 + 3 * (size_t)n + 1); FILE *f = b ? fopen(tmp, "wb") : NULL; if (!f) { free(b); return 0; }
    size_t all = 44 + 3 * (size_t)n + (n & 1); memcpy(b, "RIFF....WAVEfmt ", 16); put(b + 4, all - 8, 4); put(b + 16, 16, 4); put(b + 20, 1, 2); put(b + 22, 1, 2); put(b + 24, 48000, 4); put(b + 28, 144000, 4); put(b + 32, 3, 2); put(b + 34, 24, 2); memcpy(b + 36, "data", 4); put(b + 40, 3 * n, 4); b[all - 1] = 0;
    for (int i = 0; i < n; i++) { float v = x[i] > 1 ? 1 : x[i] < -1 ? -1 : x[i]; put(b + 44 + 3 * i, (uint32_t)(int32_t)lrintf(v * 8388607), 3); }
    int ok = fwrite(b, 1, all, f) == all; ok &= !fflush(f) && !fsync(fileno(f)); ok &= !fclose(f); free(b); if (!ok || rename(tmp, path)) { unlink(tmp); return 0; } return 1;
}
float *wav_read(const char *path, int most, int *n)
{
    *n = 0; FILE *f = fopen(path, "rb"); if (!f) return NULL; fseek(f, 0, SEEK_END); long l = ftell(f); rewind(f); uint8_t *b = l > 44 && l < 64 << 20 ? malloc(l) : NULL; int got = b && fread(b, 1, l, f) == (size_t)l; fclose(f);
    if (!got || memcmp(b, "RIFF", 4) || memcmp(b + 8, "WAVE", 4)) { free(b); return NULL; }
    int kind = 0, ch = 0, bits = 0; uint32_t rate = 0; float *o = NULL;
    for (long p = 12; p + 8 <= l;) { uint32_t z = get(b + p + 4, 4); const uint8_t *d = b + p + 8; long room = l - p - 8; if (z > (uint32_t)room) z = room;
        if (!memcmp(b + p, "fmt ", 4) && z >= 16) { kind = get(d, 2); ch = get(d + 2, 2); rate = get(d + 4, 4); bits = get(d + 14, 2); if (kind == 0xfffe && z >= 26) kind = get(d + 24, 2); }
        else if (!memcmp(b + p, "data", 4)) {
            int w = bits / 8; if (ch < 1 || ch > 32 || rate < 8000 || rate > 384000 || !((kind == 1 && (bits == 16 || bits == 24 || bits == 32)) || (kind == 3 && bits == 32))) break;
            long k = z / (w * ch); double step = rate / 48000., len = k / step; if (len > most) len = most; int m = (int)len; if (m < 1 || !(o = malloc(m * sizeof *o))) break;
            for (int i = 0; i < m; i++) { double at = i * step; long a = (long)at; float v[2] = {0, 0}; for (int q = 0; q < 2; q++) { long j = a + q < k ? a + q : k - 1; for (int c = 0; c < ch; c++) { uint32_t r = get(d + (j * ch + c) * w, w); float y; if (kind == 3) memcpy(&y, &r, 4); else y = (int32_t)(r << (32 - bits)) / 2147483648.f; v[q] += isfinite(y) ? y / ch : 0; } } o[i] = v[0] + (v[1] - v[0]) * (float)(at - a); }
            *n = m; break; }
        p += 8 + (long)z + (z & 1); }
    free(b); return o;
}
