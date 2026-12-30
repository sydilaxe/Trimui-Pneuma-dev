/* for tests: fx in.f32 out.f32 name=value ...: the synthesis effect on a recording, mono in, stereo out, both halves of it as the app runs them (the
 * listening half a piece late, as it would be) */
#include "../src/pn_fx.h"
#include "../src/pn_tape.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
int main(int c, char **v)
{
    Pn *s = malloc(pn_size()); Fx *x = malloc(sizeof *x); pn_init(s); fx_init(x); float rec = 0, keep = 0, tell = 0, show = 0, tape = 0, hits = 0; static Tape tp; unsigned nh = 0;
    FxParams P = {.R = {.speed = 1, .detail = 1, .breath = 1}, .Y = {.cutoff = .6f, .res = .2f, .loud = .3f, .bright = .3f, .release = .2f, .voices = 6}, .G = {0, .5f, .3f, 0, 0}, .gate = .004f, .sens = .5f};
    for (int i = 3; i < c; i++) { char *e = strchr(v[i], '='); if (!e) continue; *e++ = 0; float q = atof(e);
#define K(n, d) if (!strcmp(v[i], n)) d = q
        K("own", P.own); K("resyn", P.resyn); K("synth", P.synth); K("voc", P.voc); K("tex", P.G.amount); K("pitch", P.R.pitch); K("formant", P.R.formant); K("speed", P.R.speed); K("spread", P.R.spread); K("blur", P.R.blur); K("detail", P.R.detail); K("breath", P.R.breath); K("harm", P.R.harm); K("sub", P.R.sub); K("pull", P.R.pull); K("scale", P.R.scale); K("key", P.R.key); K("wave", P.Y.wave); K("shape", P.Y.shape); K("cutoff", P.Y.cutoff); K("res", P.Y.res); K("loud", P.Y.loud); K("bright", P.Y.bright); K("attack", P.Y.attack); K("release", P.Y.release); K("glide", P.Y.glide); K("voices", P.Y.voices); K("gpitch", P.G.pitch); K("morph", P.Y.morph); K("fm", P.Y.fm); K("ratio", P.Y.ratio); K("feedback", P.Y.feedback); K("fold", P.Y.fold); K("sym", P.Y.symmetry); K("gate", P.Y.gate); K("env", P.Y.env); K("decay", P.Y.decay); K("eatt", P.Y.attack2); K("esus", P.Y.sustain); K("erel", P.Y.release2); K("legato", P.Y.legato); K("onlyslur", P.Y.onlyslur); K("lo", P.lo); K("hi", P.hi); K("tape", tape); K("hits", hits); K("open", P.Y.open); K("sens", P.sens); K("up", P.up); K("down", P.down); K("follow", show); K("octave", P.Y.octave); K("reach", P.G.reach); K("wave2", P.Y.wave2); K("step2", P.Y.step2); K("mix2", P.Y.mix2); K("filter", P.Y.filter); K("dirt", P.Y.dirt); K("drive", P.Y.drive); K("harmony", P.harmony); K("arp", P.arp); K("order", P.order); K("keep", keep); K("tell", tell); K("rec", rec); K("chords", P.chords);
        if (!strcmp(v[i], "play")) P.from = FX_PLAYED, P.play[P.nplay] = q, P.vol[P.nplay++] = 1; }
    FILE *f = fopen(v[1], "rb"), *o = fopen(v[2], "wb"); if (!f || !o) return 1; static float in[512], a[512], b[512], L[512], R[512], y[1024]; long n = 0; clock_t au = 0, li = 0, t; PnParams p = {.listen = 1, .gate = P.gate};
    if (rec > 0) pr_next(&x->pr);
    while (fread(in, 4, 512, f) == 512) { if (tape > 0) { if (!n || (n * 512 > tape * 48000 && atomic_load(&tp.state) == TP_RECORD)) tp_next(&tp); tp_run(&tp, in, 512); } memset(L, 0, sizeof L); memset(R, 0, sizeof R); t = clock(); for (int i = 0; i < 512; i += 64) { fx_play(x, &P, in + i, L + i, R + i, 0, 64); if (show > 0) printf("%.4f\n", (float)x->follow); if (hits > 0 && x->hits != nh) nh = x->hits, printf("%.4f\n", (n * 512 + i) / 48000.); } au += clock() - t;
        t = clock(); pn_process(s, &p, in, a, b, 0, 512); fx_listen(x, &P, s, (unsigned)(n + 1) * 512); li += clock() - t; if (keep > 0 && n * 512 > keep * 48000) P.keep = 1; if (tell > 0 && n % 4 == 0) printf("%.3f %.3f\n", (float)x->hollow, (float)x->rough); if (rec > 0 && n * 512 > rec * 48000 && x->pr.state == PR_RECORD) pr_next(&x->pr);
        for (int i = 0; i < 512; i++) y[2 * i] = L[i], y[2 * i + 1] = R[i]; fwrite(y, 8, 512, o); n++; }
    double T = CLOCKS_PER_SEC * (n * 512 / 48000.); fprintf(stderr, "audio %.2f%% listen %.2f%%", 100 * au / T, 100 * li / T); fclose(f); fclose(o); free(s); free(x); return 0;
}
