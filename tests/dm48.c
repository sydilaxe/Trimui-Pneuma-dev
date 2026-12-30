/* for tests/dm48_test.py: one voice of one of DM48 Engine's engines, held for 2 s:  dm48 engine out.f32 note breath knob knob knob knob */
#include "../src/pn_dm48.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
static DmVoice v;
int main(int c, char **a)
{
    if (c < 9) return 2; int k = atoi(a[1]); float note = atof(a[3]), breath = atof(a[4]), p[4], e = 0; for (int i = 0; i < 4; i++) p[i] = atof(a[5 + i]); dm_start(&v, 3); FILE *f = fopen(a[2], "wb"); if (!f) return 1;
    for (int i = 0; i < 6000; i++) { float o[16], d = breath - e, n; d = d > breath / 30 ? breath / 30 : d; n = e + d; dm_play(k, &v, 440 * powf(2, (note - 69) / 12), e, n, .5f, p, .3f, o, 16); e = n; fwrite(o, 4, 16, f); } return fclose(f);
}
