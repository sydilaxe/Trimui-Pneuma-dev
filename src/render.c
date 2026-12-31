/* for tests. render events.txt out.f32 seconds model=.. ... : "time b0 b1 [b2]" lines played by pn_wind, stereo float out
 * render mic in.f32 out.f32 model=..: a recording plays pn_wind through pn_split and pn_midi */
#include "pn_midi.h"
#include "pn_wind.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static PwSynth S; static PwParams P;
static void to(void *u, int a, int b, int c) { (void)u; uint8_t m[3] = {a, b, c < 0 ? 0 : c}; pw_midi(&S, &P, m, c < 0 ? 2 : 3); }
int main(int c, char **v)
{
    if (c < 4) return 2;
    int mic = !strcmp(v[1], "mic"); pw_init(&S); pw_defaults(&P);
    for (int i = 4; i < c; i++) { char *e = strchr(v[i], '='); if (!e) continue; *e++ = 0; float x = atof(e);
        if (!strcmp(v[i], "model")) P.model = x; if (!strcmp(v[i], "bright")) P.bright = x; if (!strcmp(v[i], "air")) P.air = x; if (!strcmp(v[i], "growl")) P.growl = x; if (!strcmp(v[i], "vib")) P.vibrato = x; if (!strcmp(v[i], "space")) P.space = x; if (!strcmp(v[i], "mono")) P.mono = x; if (!strcmp(v[i], "bend")) P.bend_range = x; }
    FILE *f = fopen(v[mic ? 2 : 1], "rb"), *o = fopen(v[mic ? 3 : 2], "wb"); if (!f || !o) return 1; clock_t cpu = 0; long t = 0; float L[64], R[64], b[128];
    if (mic) { Pn *s = malloc(pn_size()); pn_init(s); PmParams mp; Pm mm; pm_defaults(&mp, PM_MPE); pm_init(&mm); P.mpe = PZ_ON; PnParams p = {0, .5f, 0, 0, 0, 0, 0, 0}; float in[64], a[64], q[64]; size_t n;
        while ((n = fread(in, 4, 64, f)) > 0) { memset(L, 0, 256); memset(R, 0, 256); clock_t k = clock(); pn_process(s, &p, in, a, q, 0, n); PnHeard hd = *pn_heard(s); pn_shine(s, &p, &hd); pm_tick(&mm, &mp, &hd, to, 0); pw_process(&S, &P, L, R, n); cpu += clock() - k; for (size_t i = 0; i < n; i++) b[2 * i] = L[i], b[2 * i + 1] = R[i]; fwrite(b, 8, n, o); t += n; }
    } else { double at = -1; int m[3] = {0}; char ln[80]; int have = 0; long end = atof(v[3]) * 48000;
        for (; t < end; t += 64) { for (;;) { if (!have) { m[2] = -1; if (!fgets(ln, 80, f)) { at = 1e9; } else sscanf(ln, "%lf %d %d %d", &at, m, m + 1, m + 2); have = 1; } if (at * 48000 > t + 63) break; to(0, m[0], m[1], m[2]); have = 0; }
            memset(L, 0, 256); memset(R, 0, 256); clock_t k = clock(); pw_process(&S, &P, L, R, 64); cpu += clock() - k; for (int i = 0; i < 64; i++) b[2 * i] = L[i], b[2 * i + 1] = R[i]; fwrite(b, 8, 64, o); } }
    fprintf(stderr, "cpu %.2f %%\n", 100. * cpu / CLOCKS_PER_SEC / (t / 48000.)); return 0;
}
