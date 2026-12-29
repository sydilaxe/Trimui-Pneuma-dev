/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Pneuma on the Brick. The audio thread plays the wind models and mixes; a thread of its own takes the mic apart, one
 * 512-frame piece at a time, so its bursts of work never hold up the sound (64 ms, mic to effect, two pieces of it for this). */
#define _GNU_SOURCE
#include <SDL2/SDL.h>
#include <math.h>
#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include "brick_input.h"
#include "gfx.h"
#include "midi.h"
#include "perflog.h"
#include "pn_midi.h"
#include "pn_mpe.h"
#include "pn_scale.h"
#include "pn_wind.h"
#include "usbaudio.h"
#define W 640
#define H 480
enum { M_HORN, M_MIC, M_BOTH }; static const char *const modes[] = {"MIDI PLAYS IT", "MIC, TAKEN APART", "MIC PLAYS IT"};
enum { P_MODE, P_MODEL, P_BRIGHT, P_AIRN, P_GROWL, P_VIB, P_SPACE, P_BEND, P_SLUR, P_LEVEL, P_KEY, P_NOTES, P_TUNE, P_BODY, P_SPLIT, P_SOURCE, P_KIND, P_DRONE, P_HALL, P_GATE, P_DRY, P_MPE, P_OUT, P_PORT, P_STEPS, P_FEEDS, P_N };
static const struct { const char *name; float lo, hi, step, def; } par[P_N] = {
    {"What plays", 0, 2, 1, 0}, {"Instrument", 0, 3, 1, 0}, {"Brightness", 0, 1, .02f, .5f}, {"Breath noise", 0, 1, .02f, .25f}, {"Growl", 0, 1, .02f, 0}, {"Vibrato", 0, 1, .02f, .15f}, {"Space", 0, 1, .02f, .25f}, {"Bend range", 1, 48, 1, 2}, {"One note, slurred", 0, 1, 1, 1}, {"Instrument level", 0, 1, .02f, .8f}, {"Key", 0, 11, 1, 0}, {"Notes in the key", 0, PS_SCALES - 1, 1, 0}, {"Tuning", 0, PT_MAX - 1, 1, 0},
    {"Mic: body size", -1, 1, .05f, 0}, {"Mic: tone to breath", 0, 1, .02f, .5f}, {"Mic: own to replaced", 0, 1, .02f, 0}, {"Mic: replaced by", 0, 2, 1, 0}, {"Mic: drone note", 0, 60, 1, 0}, {"Mic: breath hall", 0, 1, .02f, .3f}, {"Mic: gate", 0, 1, .02f, .2f}, {"Mic: straight through", 0, 1, .02f, 0}, {"MPE coming in", 0, 3, 1, 0}, {"Send MIDI", 0, 2, 1, 0}, {"Send it to", 0, 16, 1, 0}, {"New note at each step", 0, 1, 1, 0}, {"Outputs 3-6 to pedals", 0, 1, 1, 1}};
static _Atomic float val[P_N]; static float g(int i) { return atomic_load_explicit(&val[i], memory_order_relaxed); }
static _Atomic float stick[4]; static atomic_int frozen, panic_, run = 1;
static PwSynth syn; static float mic_in[8192], mic_l[8192], mic_r[8192], mic_f[PN_FEEDS][8192], feed_now[PN_FEEDS][4096]; static atomic_uint in_w, out_w; static unsigned out_r; static sem_t go; static atomic_uint late;
static _Atomic float m_in, m_out; static struct { uint8_t b[3], n, dm; } evq[512]; static atomic_uint ev_w, ev_r; static _Atomic float h_hz[PN_VOICES], h_breath, h_bright; static atomic_uint m_on;
static pthread_mutex_t evm = PTHREAD_MUTEX_INITIALIZER, txm = PTHREAD_MUTEX_INITIALIZER;
static void ev_put(const uint8_t *b, int n, int dm) { pthread_mutex_lock(&evm); unsigned w = atomic_load(&ev_w); if (w - atomic_load(&ev_r) < 512) { memcpy(evq[w & 511].b, b, n); evq[w & 511].n = n, evq[w & 511].dm = dm; atomic_store(&ev_w, w + 1); } pthread_mutex_unlock(&evm); }
/* out: to one port by name, or to all but the one that is playing, so nothing goes back where it came from */
enum { S_OFF, S_MPE, S_ONE }; static atomic_int to_dev = -1, from_dev = -1; static char to_name[40]; static PnMpe mpe;
static atomic_uint dm48;           /* a bit for each port that is a DM48X: it never says it sends a channel for each hole */
static int is_dm(int dev) { return dev >= 0 && dev < 32 && atomic_load(&dm48) >> dev & 1; }
static int how(int dm) { int h = g(P_MPE); return h == PZ_AUTO && dm ? PZ_EACH : h; }
static void tx(void *u, const uint8_t *m, int n) { (void)u; int d = atomic_load(&to_dev); if (d >= 0) midi_send_to(d, m, n); else if (d == -1) { int f = (int)g(P_MODE) == M_HORN ? atomic_load(&from_dev) : -1; midi_send_except(f, m, n); } }
static void to_synth(void *u, int a, int b, int c) { (void)u; uint8_t m[3] = {a, b, c < 0 ? 0 : c}; if ((int)g(P_MODE) == M_BOTH) ev_put(m, c < 0 ? 2 : 3, 0); }
static void to_port(void *u, int a, int b, int c) { uint8_t m[3] = {a, b, c < 0 ? 0 : c}; tx(u, m, c < 0 ? 2 : 3); }
/* on brickio's reader thread, as the bytes arrive */
static struct { uint8_t st, d[2]; int nd, sx; } rp[48]; static PsHeld snapped;
static void raw(int dev, const uint8_t *b, int n, uint64_t t, void *u)
{
    (void)t; (void)u; if (dev < 0 || dev >= 48 || (int)g(P_MODE) != M_HORN) return;
    for (int i = 0; i < n; i++) { uint8_t x = b[i]; if (x >= 0xf8) continue;
        if (x & 0x80) { rp[dev].sx = x == 0xf0; rp[dev].st = x < 0xf0 ? x : 0; rp[dev].nd = 0; continue; }
        if (rp[dev].sx || !rp[dev].st) continue;
        rp[dev].d[rp[dev].nd++] = x; int need = (rp[dev].st & 0xe0) == 0xc0 ? 1 : 2; if (rp[dev].nd < need) continue;
        uint8_t m[3] = {rp[dev].st, rp[dev].d[0], need > 1 ? rp[dev].d[1] : 0}; rp[dev].nd = 0; atomic_store(&from_dev, dev); atomic_store(&m_on, SDL_GetTicks()); if (!ps_midi(&snapped, g(P_NOTES), g(P_KEY), m, need + 1)) continue;
        ev_put(m, need + 1, is_dm(dev));
        int s = g(P_OUT); if (s == S_MPE) { pthread_mutex_lock(&txm); pt_get(g(P_TUNE), g(P_KEY), mpe.tune); pe_in(&mpe, how(is_dm(dev)), g(P_BEND), m, need + 1, tx, 0); pthread_mutex_unlock(&txm); } else if (s == S_ONE) tx(0, m, need + 1); }
}
static void ftz(void) {
#if defined(__aarch64__)
    uint64_t f; __asm__ volatile("mrs %0, fpcr" : "=r"(f)); __asm__ volatile("msr fpcr, %0" : : "r"(f | 1u << 24));
#endif
}
static void *worker(void *u)
{
    (void)u; ftz(); struct sched_param sp = {60}; pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp); Pn *s = malloc(pn_size()); pn_init(s); Pm mm, mo; pm_init(&mm); pm_init(&mo); PmParams mp, op; pm_defaults(&mp, PM_MPE); pm_defaults(&op, PM_MPE); int sent = 0; static float in[512], l[512], r[512], fd[PN_FEEDS][512]; float *const fp[PN_FEEDS] = {fd[0], fd[1], fd[2], fd[3]}; unsigned rd = 0; int was = -1;
    while (atomic_load(&run)) { sem_wait(&go); unsigned w = atomic_load(&in_w); if (w - rd < 512) continue; if (w - rd > 4096) rd = w - 512, atomic_fetch_add(&late, 1);
        for (int i = 0; i < 512; i++) in[i] = mic_in[(rd + i) & 8191]; rd += 512; int mode = g(P_MODE);
        if (mode == M_HORN) { if (was > 0) { pm_off(&mm, &mp, to_synth, 0); if (sent) pm_off(&mo, &op, to_port, 0); sent = 0; pn_panic(s); } was = mode; atomic_store(&out_w, atomic_load(&out_w) + 512); continue; }
        if (atomic_load(&panic_) & 2) { atomic_fetch_and(&panic_, ~2); pn_panic(s); pm_off(&mm, &mp, to_synth, 0); if (sent) pm_off(&mo, &op, to_port, 0); }
        int so = g(P_OUT); if (so != sent) { if (sent) pm_off(&mo, &op, to_port, 0); pm_init(&mo); pm_defaults(&op, so == S_ONE ? PM_MONO : PM_MPE); sent = so; }
        was = mode; mp.steps = op.steps = g(P_STEPS) > .5f; float dn = g(P_DRONE), gt = g(P_GATE);
        PnParams p = {.body = g(P_BODY) + atomic_load(&stick[0]), .air = g(P_SPLIT) + .5f * atomic_load(&stick[1]), .source = g(P_SOURCE) + atomic_load(&stick[2]), .kind = g(P_KIND), .drone = dn > 0 ? 440 * powf(2, (dn + 23 - 69) / 12) : 0, .hall = g(P_HALL), .gate = gt * gt * .1f, .freeze = atomic_load(&frozen)};
        p.body = p.body < -1 ? -1 : p.body > 1 ? 1 : p.body; pn_process(s, &p, in, l, r, fp, 512); pm_tick(&mm, &mp, pn_heard(s), to_synth, 0); if (sent) pm_tick(&mo, &op, pn_heard(s), to_port, 0);
        const PnHeard *hd = pn_heard(s); for (int i = 0; i < PN_VOICES; i++) atomic_store(&h_hz[i], hd->hz[i]); atomic_store(&h_breath, hd->air); atomic_store(&h_bright, hd->bright);
        unsigned o = atomic_load(&out_w); for (int i = 0; i < 512; i++) mic_l[(o + i) & 8191] = l[i], mic_r[(o + i) & 8191] = r[i]; for (int k = 0; k < PN_FEEDS; k++) for (int i = 0; i < 512; i++) mic_f[k][(o + i) & 8191] = fd[k][i]; atomic_store(&out_w, o + 512); }
    free(s); return NULL;
}
static void process(const float *in, float *out, int n, int have, void *ud)
{
    (void)ud; static int first = 1; if (first) ftz(), first = 0; if (n > 4096) n = 4096; uint64_t t0 = perf_audio_begin(n); static float l[4096], r[4096]; memset(l, 0, n * 4); memset(r, 0, n * 4);
    int mode = g(P_MODE); static int was = -1; if (mode != was) { pw_off(&syn); was = mode; }
    static int dm;             /* the port that played the last note */
    PwParams p = {.model = g(P_MODEL), .bright = g(P_BRIGHT) + (mode == M_HORN ? .4f * atomic_load(&stick[1]) : 0), .air = g(P_AIRN), .growl = g(P_GROWL) + (mode == M_HORN && atomic_load(&stick[3]) > 0 ? atomic_load(&stick[3]) : 0), .vibrato = g(P_VIB) + (mode == M_HORN && atomic_load(&stick[2]) > 0 ? atomic_load(&stick[2]) : 0), .space = g(P_SPACE), .bend_range = g(P_BEND), .mpe = mode == M_BOTH ? PZ_ON : how(dm), .mono = mode == M_HORN && g(P_SLUR) > .5f, .level = g(P_LEVEL)};
    if (mode == M_HORN) pt_get(g(P_TUNE), g(P_KEY), p.tune);       /* from the mic the pitch is the player's own */
    if (atomic_load(&panic_) & 1) { atomic_fetch_and(&panic_, ~1); pw_off(&syn); }
    { unsigned a = atomic_load(&ev_r), b = atomic_load(&ev_w); for (; a != b; a++) if (mode != M_MIC) { PwParams q = p; int d = evq[a & 511].dm; const uint8_t *m = evq[a & 511].b; if (mode == M_HORN) { q.mpe = how(d); if ((m[0] & 0xf0) == 0x90 && m[2]) dm = d, p.mpe = q.mpe; } pw_midi(&syn, &q, m, evq[a & 511].n); } atomic_store(&ev_r, a); }
    if (mode != M_MIC) pw_process(&syn, &p, l, r, n);
    static int slot; float pk = 0, po = 0, dry = g(P_DRY); unsigned w = atomic_load(&in_w); for (int i = 0; i < n; i++) { float x = have ? .5f * (in[2 * i] + in[2 * i + 1]) : 0; mic_in[(w + i) & 8191] = x; if (fabsf(x) > pk) pk = fabsf(x); if (mode) l[i] += x * dry, r[i] += x * dry; } atomic_store(&in_w, w + n);
    slot += n; while (slot >= 512) slot -= 512, sem_post(&go);
    memset(feed_now, 0, sizeof feed_now);
    static int primed; if (mode == M_MIC || mode == M_BOTH) { unsigned o = atomic_load(&out_w); int wait = o - out_r;       /* one piece kept in hand: the worker has a whole piece's time */
        if (wait > 512 * 6) out_r = o - 512 - n, wait = 512 + n;
        if (!primed) primed = wait >= 512 + n; else if (wait < n) primed = 0, atomic_fetch_add(&late, 1);
        if (primed) { for (int i = 0; i < n; i++) { unsigned q = (out_r + i) & 8191; if (mode == M_MIC) l[i] += mic_l[q], r[i] += mic_r[q]; for (int k = 0; k < PN_FEEDS; k++) feed_now[k][i] = mic_f[k][q]; } out_r += n; } }
    else out_r = atomic_load(&out_w), primed = 0;
    for (int i = 0; i < n; i++) { out[2 * i] = l[i] > 1 ? 1 : l[i] < -1 ? -1 : l[i]; out[2 * i + 1] = r[i] > 1 ? 1 : r[i] < -1 ? -1 : r[i]; if (fabsf(l[i]) > po) po = fabsf(l[i]); }
    float a = atomic_load(&m_in), b = atomic_load(&m_out); atomic_store(&m_in, pk > a ? pk : a * .97f); atomic_store(&m_out, po > b ? po : b * .97f); perf_audio_end(t0);
}
/* every channel of the interface: 1-2 the mix, then a mono feed each for pedals: 3 breath, 4 tone, 5 the replacement, 6 the mic as it came (in time with the rest) */
static void process_mc(const float *in, int ic, float *out, int oc, int n, int have, void *ud)
{
    static float a[8192], b[8192]; if (n > 4096) n = 4096; for (int i = 0; i < n; i++) a[2 * i] = have && ic > 0 ? in[i * ic] : 0, a[2 * i + 1] = have && ic > 1 ? in[i * ic + 1] : a[2 * i];
    process(a, b, n, have, ud); static const int src[4] = {PN_BREATH, PN_TONE, PN_REPL, PN_DRY}; int fe = g(P_FEEDS) > .5f;
    for (int i = 0; i < n; i++) for (int c = 0; c < oc; c++) { float x = oc == 1 ? .5f * (b[2 * i] + b[2 * i + 1]) : c < 2 ? b[2 * i + c] : c < 6 && fe ? feed_now[src[c - 2]][i] : 0; out[i * oc + c] = x > 1 ? 1 : x < -1 ? -1 : x; }
}
static void opened(int f, const char *d) { perf_audio_open(48000, f, d); }
/* ------------------------------------------------------------ screen (as Switchboard's) */
static SDL_Window *win; static SDL_Renderer *ren; static SDL_Texture *tex; static uint32_t fb[W * H]; static int reset;
static void make_screen(int r) { if (tex) SDL_DestroyTexture(tex), tex = NULL; if (r) { if (ren) SDL_DestroyRenderer(ren); ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED); if (!ren) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE); } SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1"); tex = ren ? SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, W, H) : NULL; if (tex) SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_NONE); }
static void wake(void) { const char *c = getenv("SK_SCREEN_WAKE"); if (!c || !*c) return; pid_t p = fork(); if (!p) { if (!fork()) { execl("/bin/sh", "sh", c, (char *)NULL); _exit(127); } _exit(0); } if (p > 0) waitpid(p, NULL, 0); }
static void present(void) { static int f; for (int i = 0; i < W * H; i++) fb[i] |= 0xff000000u; if (reset) make_screen(reset == 2), reset = 0; int bad = !tex || SDL_UpdateTexture(tex, NULL, fb, W * 4) < 0; if (ren) { SDL_RenderClear(ren); if (tex) bad |= SDL_RenderCopy(ren, tex, NULL, NULL) < 0; SDL_RenderPresent(ren); } if (bad && f % 60 == 59) make_screen(1); if (++f == 10) wake(); if (f == 85 && getenv("SK_SCREEN_WAKE")) make_screen(1); }
#define BG 0x12181b
#define PAN 0x1d272b
#define INK 0xe6ecea
#define DIM 0x86969a
#define ACC 0x64c8b4
#define HOT 0xf08c5a
static void txt(int x, int y, const char *s, uint32_t c) { gfx_text(x, y, s, c, FONT_SMALL); }
static int cur; static char note[96]; static Uint32 note_t; static void say(const char *s) { snprintf(note, sizeof note, "%s", s); note_t = SDL_GetTicks(); }
static void nname(float hz, char *o) { static const char *const nn[] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"}; float n = 69 + 12 * log2f(hz / 440); int k = lrintf(n); sprintf(o, "%s%d %+d", nn[((k % 12) + 12) % 12], k / 12 - 1, (int)lrintf((n - k) * 100)); }
static void meter(int x, int y, const char *s, float v, uint32_t c) { txt(x, y, s, DIM); gfx_fill(x + 70, y + 3, 200, 12, PAN); v = v < 1e-4f ? 0 : 1 + 20 * log10f(v) / 54; gfx_fill(x + 70, y + 3, (int)(200 * (v < 0 ? 0 : v > 1 ? 1 : v)), 12, v > .97f ? HOT : c); }
static void shown(int i, char *o)
{
    float v = g(i); static const char *const keys[] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"}; static const char *const kinds[] = {"bowed strings", "reed", "glass"};
    switch (i) { case P_MODE: strcpy(o, modes[(int)v]); break; case P_MODEL: strcpy(o, pw_names[(int)v]); break; case P_KIND: strcpy(o, kinds[(int)v]); break; case P_DRONE: if (v < 1) strcpy(o, "follows you"); else nname(440 * powf(2, (v + 23 - 69) / 12), o), *strchr(o, ' ') = 0; break; case P_MPE: strcpy(o, v < 1 ? is_dm(atomic_load(&from_dev)) ? "DM48X: a channel a note" : "when it says so" : v < 2 ? "yes" : v < 3 ? "no" : "a channel a note"); break; case P_OUT: strcpy(o, v < 1 ? "no" : v < 2 ? "as MPE" : "on one channel"); break; case P_PORT: snprintf(o, 40, "%.39s", to_name[0] ? to_name : "all but the player"); break; case P_SLUR: case P_STEPS: case P_FEEDS: strcpy(o, v > .5f ? "yes" : "no"); break; case P_KEY: strcpy(o, keys[(int)v]); break; case P_NOTES: strcpy(o, ps_name(v)); break; case P_TUNE: snprintf(o, 40, "%s", pt_name(v)); break; case P_BEND: sprintf(o, "%d semitones", (int)v); break; default: sprintf(o, par[i].lo < 0 ? "%+d%%" : "%d%%", (int)lrintf(v * 100)); }
}
static void draw(void)
{
    gfx_clear(BG); int mode = g(P_MODE); gfx_text(16, 10, "PNEUMA", ACC, FONT_LARGE); txt(190, 18, modes[mode], INK); if (atomic_load(&frozen)) txt(520, 18, "FROZEN", HOT); char t[96], a[40]; meter(16, 50, "In", atomic_load(&m_in), ACC); meter(330, 50, "Out", atomic_load(&m_out), ACC);
    if (mode) { int x = 16; for (int i = 0; i < PN_VOICES; i++) { float hz = atomic_load(&h_hz[i]); if (hz > 0) { nname(hz, a); txt(x, 76, a, INK); x += 110; } } if (x == 16) txt(16, 76, "Listening", DIM); snprintf(t, sizeof t, "breath %d  bright %d", (int)(atomic_load(&h_breath) * 100), (int)(atomic_load(&h_bright) * 100)); txt(430, 76, t, DIM); }
    else { snprintf(t, sizeof t, midi_count() ? "Playing from: %.40s" : "Plug a wind controller or keyboard into the top port", midi_name()); txt(16, 76, t, SDL_GetTicks() - atomic_load(&m_on) < 200 ? INK : DIM); }
    int top = cur - 5; if (top > P_N - 11) top = P_N - 11; if (top < 0) top = 0; for (int i = 0; i < 11; i++) { int k = top + i, y = 108 + i * 30, used = k == 0 || (k >= P_KEY && k <= P_TUNE ? mode == M_HORN : k < P_BODY ? mode != M_MIC : k == P_GATE || k == P_DRY || k == P_STEPS || k == P_FEEDS ? mode != M_HORN : k == P_MPE ? mode == M_HORN : k == P_OUT ? 1 : k == P_PORT ? g(P_OUT) > .5f : mode == M_MIC); gfx_fill(12, y - 4, W - 24, 27, k == cur ? 0x2c4047 : PAN); if (k == cur) gfx_fill(12, y - 4, 4, 27, ACC); txt(28, y, par[k].name, used ? INK : 0x506065); shown(k, a); txt(330, y, a, used ? ACC : 0x506065); if (par[k].step < 1) gfx_fill(480, y + 6, (int)(140 * (g(k) - par[k].lo) / (par[k].hi - par[k].lo)), 6, used ? ACC : 0x506065); }
    gfx_fill(0, H - 34, W, 34, PAN); txt(16, H - 26, note[0] && SDL_GetTicks() - note_t < 4000 ? note : mode == M_MIC ? "LEFT/RIGHT change  Y usual  hold R1 freeze  START silence" : "LEFT/RIGHT change  Y usual  L1 what plays  START silence", DIM);
}
static int dirty, announce; static Uint32 dirty_t;
static void look_ports(void)       /* the chosen port by its name: numbers move when something is unplugged */
{
    static unsigned gen = ~0u; static int cnt = -1, was = -9, so = -1; unsigned q = midi_ports_gen(); int n = midi_count(), d = -1; char nm[40];
    if (to_name[0]) { d = -2; for (int i = 0; i < n; i++) if (midi_port_name(i, nm, sizeof nm) && !strcmp(nm, to_name)) { d = i; break; } }
    if (d != was || q != gen || n != cnt || (int)g(P_OUT) != so) { if (so == S_MPE && (int)g(P_OUT) != so) { pthread_mutex_lock(&txm); pe_off(&mpe, tx, 0); pthread_mutex_unlock(&txm); } if (q != gen) atomic_store(&from_dev, -1); { unsigned b = 0; const char *as = getenv("PN_DM48"); for (int i = 0; i < n && i < 32; i++) if (midi_port_name(i, nm, sizeof nm) && (pz_is_dm48(nm) || (as && atoi(as) == i))) b |= 1u << i; atomic_store(&dm48, b); }       /* PN_DM48: tests, whose ports have no names */ atomic_store(&to_dev, d); was = d; gen = q; cnt = n; so = g(P_OUT); announce = so == S_MPE; }
    if (announce && n) { announce = 0; pthread_mutex_lock(&txm); pe_announce(tx, 0); pthread_mutex_unlock(&txm); }
}
static void next_port(int d) { int n = midi_count(), at = 0; char nm[40]; for (int i = 0; i < n; i++) if (to_name[0] && midi_port_name(i, nm, sizeof nm) && !strcmp(nm, to_name)) at = i + 1; at = (at + d + n + 1) % (n + 1); pthread_mutex_lock(&txm); pe_off(&mpe, tx, 0); pthread_mutex_unlock(&txm); if (!at || !midi_port_name(at - 1, to_name, sizeof to_name)) to_name[0] = 0; dirty = 1; dirty_t = SDL_GetTicks(); }
static void set(int i, float v) { v = v < par[i].lo ? par[i].lo : v > par[i].hi ? par[i].hi : v; if (i == P_TUNE && v >= pt_count()) v = pt_count() - 1; atomic_store(&val[i], v); dirty = 1; dirty_t = SDL_GetTicks(); }
static void save(void) { FILE *f = fopen("pneuma.new", "w"); if (!f) return; for (int i = 0; i < P_N; i++) if (i != P_PORT && i != P_TUNE) fprintf(f, "%s=%g\n", par[i].name, g(i)); fprintf(f, "Port=%s\nTuning=%s\n", to_name, pt_name(g(P_TUNE))); int ok = !fflush(f) && !fsync(fileno(f)); if (!fclose(f) && ok) rename("pneuma.new", "pneuma.txt"); dirty = 0; }
static void load(void) { for (int i = 0; i < P_N; i++) atomic_store(&val[i], par[i].def); pt_load("tunings.txt"); FILE *f = fopen("pneuma.txt", "r"); char l[100]; if (!f) return; while (fgets(l, 100, f)) { char *e = strchr(l, '='); if (!e) continue; *e = 0; if (!strcmp(l, "Port")) { snprintf(to_name, sizeof to_name, "%.*s", (int)strcspn(e + 1, "\r\n"), e + 1); continue; } if (!strcmp(l, "Tuning")) { e[1 + strcspn(e + 1, "\r\n")] = 0; atomic_store(&val[P_TUNE], pt_find(e + 1)); continue; }        /* by name: the file may have changed */
        for (int i = 0; i < P_N; i++) if (!strcmp(l, par[i].name)) { float v = strtof(e + 1, NULL); if (v >= par[i].lo && v <= par[i].hi) atomic_store(&val[i], v); } } fclose(f); }
static void press(int k) { int big = k == BI_L2 || k == BI_R2, d = k == BI_LEFT || k == BI_L2 ? -1 : k == BI_RIGHT || k == BI_R2 ? 1 : 0; if (k == BI_UP) cur = (cur + P_N - 1) % P_N; if (k == BI_DOWN) cur = (cur + 1) % P_N; if (d && cur == P_PORT) next_port(d); else if (d) set(cur, g(cur) + d * par[cur].step * (big ? par[cur].step < 1 ? 5 : 12 : 1)); if (k == BI_Y) set(cur, par[cur].def); if (k == BI_L1) set(P_MODE, ((int)g(P_MODE) + 1) % 3); if (k == BI_START) { pthread_mutex_lock(&txm); if (g(P_OUT) > .5f) { pe_off(&mpe, tx, 0); for (int c = 0; c < 16; c++) { uint8_t m[3] = {0xb0 | c, 123, 0}; tx(0, m, 3); } } pthread_mutex_unlock(&txm); atomic_store(&panic_, 3); atomic_store(&frozen, 0); say("Silence"); } }
int main(int argc, char **argv)
{
    load(); sem_init(&go, 0, 0); pw_init(&syn); pthread_t th;
    if (argc == 5 && !strcmp(argv[1], "--file")) {      /* tests: a mono float file through the same two threads */
        set(P_MODE, atoi(argv[4])); pthread_create(&th, NULL, worker, NULL); FILE *i = fopen(argv[2], "rb"), *o = fopen(argv[3], "wb"); float m[64], s[128], q[384]; while (fread(m, 4, 64, i) == 64) { for (int k = 0; k < 64; k++) s[2 * k] = s[2 * k + 1] = m[k]; process_mc(s, 2, q, 6, 64, 1, 0); fwrite(q, 4, 384, o); usleep(700); } fclose(o); fprintf(stderr, "late %u\n", atomic_load(&late)); return 0; }
    perf_init("PN", NULL); mlockall(MCL_CURRENT | MCL_FUTURE); SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_JOYSTICK) < 0) { fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 1; }
    SDL_ShowCursor(SDL_DISABLE); win = SDL_CreateWindow("Pneuma", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 1024, 768, SDL_WINDOW_SHOWN | (getenv("PN_WINDOWED") ? 0 : SDL_WINDOW_FULLSCREEN)); if (!win) return 1;
    make_screen(1); gfx_target(fb); bi_init("PN"); bi_open_joysticks(); pthread_create(&th, NULL, worker, NULL); pe_init(&mpe); midi_set_raw(raw, NULL); midi_start(getenv("PN_MIDI"), NULL);
    UaConfig ac = {.app = "PN", .process = process, .process_mc = process_mc, .log = perf_log, .settings = "audio.txt", .opened = opened}; ua_start(&ac);
    int held[BI_COUNT] = {0}; Uint32 rep = 0; const char *script = getenv("PN_KEYS"); int fr = 0, shot = 0;
    for (int go_on = 1; go_on;) { Uint32 t0 = SDL_GetTicks(); SDL_Event e;
        while (SDL_PollEvent(&e)) { if (e.type == SDL_QUIT) go_on = 0; else if (e.type == SDL_AUDIODEVICEADDED || e.type == SDL_AUDIODEVICEREMOVED) ua_event(&e); else if (e.type == SDL_RENDER_TARGETS_RESET) reset = 1; else if (e.type == SDL_RENDER_DEVICE_RESET) reset = 2; else if (e.type == SDL_JOYDEVICEADDED) bi_open_joysticks();
            BiEvent v[8]; int n = bi_event(&e, v, 8); for (int i = 0; i < n; i++) { if (v[i].type == BI_EV_STICK) { atomic_store(&stick[v[i].stick * 2], v[i].x); atomic_store(&stick[v[i].stick * 2 + 1], v[i].y); continue; } held[v[i].button] = v[i].down; if (v[i].button == BI_R1) atomic_store(&frozen, v[i].down); if (!v[i].down) continue; if (v[i].button == BI_MENU) go_on = 0; else press(v[i].button), rep = t0 + 350; } }
        static const int rk[] = {BI_UP, BI_DOWN, BI_LEFT, BI_RIGHT, BI_L2, BI_R2}; if (t0 > rep) for (int i = 0; i < 6; i++) if (held[rk[i]]) press(rk[i]), rep = t0 + 50;
        { MidiEv junk[64]; while (midi_poll(junk, 64) == 64) ; } look_ports();
        int nt = ua_tick(); for (int b = 1; b <= UA_NOTE_LAST; b <<= 1) if (nt & b) { char x[96]; say(ua_note_text(b, x, sizeof x)); perf_log("AUDIO", "%s", x); }
        draw(); if (script && *script && ++fr > 20 && fr % 6 == 0) { char c = *script++; if (c == '!') { char p[60]; sprintf(p, "shot%d.ppm", shot++); FILE *f = fopen(p, "wb"); if (!f) continue; fprintf(f, "P6 %d %d 255\n", W, H); for (int i = 0; i < W * H; i++) fputc(fb[i] >> 16, f), fputc(fb[i] >> 8, f), fputc(fb[i], f); fclose(f); } else { const char *ks = "udlrabxyLR[]stmf", *q = strchr(ks, c); if (q) press(q - ks); } }
        present(); perf_frame((uint64_t)(SDL_GetTicks() - t0) * 1000); perf_tick(); if (dirty && SDL_GetTicks() - dirty_t > 2000) save(); Uint32 d = SDL_GetTicks() - t0; if (d < 20) SDL_Delay(20 - d); }
    if (dirty) save();
    if ((int)g(P_OUT) == S_MPE) { pthread_mutex_lock(&txm); pe_off(&mpe, tx, 0); pthread_mutex_unlock(&txm); }
    ua_stop(); atomic_store(&run, 0); sem_post(&go); pthread_join(th, NULL); midi_stop(); bi_switch_close(); perf_close(); SDL_Quit(); return 0;
}
