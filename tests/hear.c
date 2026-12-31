/* for tests: hear in.f32 mode: what the mic analysis hears, a line a frame, with the MIDI it makes (mode: PM_MPE, PM_MONO, PM_CHORD) */
#include "../src/pn_midi.h"
#include "../src/pn_hiss.h"
#include "../src/pn_track.h"
#include <stdio.h>
#include <stdlib.h>
static void out(void *u, int a, int b, int c) { (void)u; printf(" %02x%02x%02x", a, b, c < 0 ? 0 : c); }
int main(int c, char **v)
{
    if (c < 3) return 2;
    FILE *f = fopen(v[1], "rb"); if (!f) return 1;
    Pn *s = malloc(pn_size()); pn_init(s); PmParams mp; Pm m; pm_defaults(&mp, atoi(v[2])); pm_init(&m); PnParams p = {.air = .5f, .gate = .004f}; float in[512], l[512], r[512]; static Ph ph; static Pt t; pt_start(&t);
    while (fread(in, 4, 512, f) == 512) { for (int i = 0; i < 512; i += 64) ph_process(&ph, in + i, 64, t.hz, .5f, p.gate, 0), pt_track(&t, in + i, 64, p.gate); p.hiss = ph.s; p.mute = ph.u > .5f; pn_process(s, &p, in, l, r, 0, 512); PnHeard hh = *pn_heard(s), *h = &hh; pn_shine(s, &p, h); printf("%.2f %.2f %.2f %.2f %.4f %.3f %.3f %.3f %.0f %.0f %.2f %.2f |", h->hz[0], h->hz[1], h->hz[2], h->hz[3], h->level, h->air, h->bright, h->throat, h->form[0], h->form[1], h->sure, h->hiss); pm_tick(&m, &mp, h, out, 0); puts(""); }
    fclose(f); free(s); return 0;
}
