/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "pn_hiss.h"
#include <math.h>
#define SR 48000.f
static float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
void ph_process(Ph *s, const float *in, int n, float note, float ready, float gate, float *top)
{
    /* two filters of two poles; a high note is let through as a voice, and only what is well over it counts as hiss */
    if (note > 20 && fabsf(note - s->was) > .04f * note) s->new_ = (int)(SR / note + SR * .008f); else if (s->new_ > 0) s->new_ -= n;
    if (note > 20) s->was = note; else s->was *= .995f;
    const float fl = clampf(1.7f * s->was, 1000, 4000), fh = clampf(5 * s->was, 3600, 9000), gl = tanf(3.14159265f * fl / SR), gh = tanf(3.14159265f * fh / SR), al = 1 / (1 + gl * (gl + 1.414f)), ah = 1 / (1 + gh * (gh + 1.414f));
    const float down = 1.f / (SR * .004f), up = 1.f / (SR * .0015f);
    const float T = note > 70 ? SR / note : 0; const int T0 = (int)T; const float T1 = T - T0;       /* a reed or a string has highs too: but they repeat, each period like the last, and an s doesn't */
    for (int i = 0; i < n; i++) {
        s->hum += (in[i] - s->hum) * .0125f; const float x = in[i] - s->hum;                       /* without what is under 95 Hz */
        float v3 = x - s->lo[1], v1 = al * (s->lo[0] + gl * v3), v2 = s->lo[1] + gl * v1; s->lo[0] = 2 * v1 - s->lo[0]; s->lo[1] = 2 * v2 - s->lo[1]; const float l = v2;
        v3 = x - s->hi[1]; v1 = ah * (s->hi[0] + gh * v3); v2 = s->hi[1] + gh * v1; s->hi[0] = 2 * v1 - s->hi[0]; s->hi[1] = 2 * v2 - s->hi[1]; const float h = x - 1.414f * v1 - v2;
        float e = x * x; s->ea += (e - s->ea) * (e > s->ea ? up : down); s->ring[s->w & 1023] = h; float u = h; if (T > 0) { const float q = s->ring[(s->w - T0) & 1023]; u = .7071f * (h - q - (s->ring[(s->w - T0 - 1) & 1023] - q) * T1); } s->w++; e = u * u; s->eh += (e - s->eh) * (e > s->eh ? up : down); e = l * l; s->el += (e - s->el) * (e > s->el ? up : down);
        if (top) top[i] = h;
    }
    const float all = sqrtf(s->ea) + 1e-9f, hi = sqrtf(s->eh) / all, lo = sqrtf(s->el) / all, a0 = .72f - .56f * ready, a = a0 > s->usual + .15f ? a0 : s->usual + .15f;       /* against how much hiss there usually is: a breathy player isn't one long s */
    const float t = n / SR; const int is = all * .7f > gate * .5f; float to = ready > 0 && is ? clampf((hi - a) / .28f, 0, 1) : 0, rise = .002f;
    /* under other sounds it is no great share of the whole: but the share leaps, and so do the highs themselves (where a note is cut off only the share does). After silence there is nothing to leap from: a note's own start isn't one */
    if (ready > 0 && is) { const float q = clampf((hi / (s->share + 1e-6f) - (3.4f - 2 * ready)) / 2, 0, 1) * clampf((hi - .11f + .08f * ready) / .06f, 0, 1) * clampf(hi * all / (s->over + 1e-7f) - 1.5f, 0, 1); if (q > to) { to = q; if (q > s->s) rise = .007f; } }
    if (is) s->share += (hi - s->share) * (1 - expf(-t / (hi > s->share ? .15f : .06f))); { const float h = hi * all; s->over += (h - s->over) * (1 - expf(-t / (h > s->over ? .15f : .06f))); } if (is) s->usual += (hi - s->usual) * (t / (hi > s->usual ? 2.5f : .8f)); if (!is) s->share += (.4f - s->share) * (1 - expf(-t / .03f));
    if (s->new_ > 0 && to > s->s) to = s->s;                       /* a new note: a period of it has to pass before it can be seen to repeat */
    s->s += (to - s->s) * (1 - expf(-t / (to > s->s ? rise : .008f)));
    to = s->s > .4f && lo < .42f ? 1 : s->s < .25f || lo > .55f ? 0 : s->u > .5f; s->u += (to - s->u) * (1 - expf(-t / .003f)); s->held = to > .5f ? s->held + n : 0;
}
