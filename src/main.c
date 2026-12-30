/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Pneuma on the Brick. Two areas: a wind controller plays the wind models; a mic drives a synthesis effect (pn_fx) and sends MIDI. The audio thread
 * makes the sound; a thread of its own listens closely, one 512-frame piece at a time, so its bursts of work never hold it up. ("Taken apart" is
 * made by that thread and so comes 64 ms late.) */
#define _GNU_SOURCE
#include <SDL2/SDL.h>
#include <dirent.h>
#include <math.h>
#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/klog.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "appupdate.h"
#include "uapanel.h"
#include "update.h"
#include "brick_input.h"
#include "gfx.h"
#include "midi.h"
#include "namepop.h"
#include "perflog.h"
#include "pn_fx.h"
#include "pn_midi.h"
#include "pn_mpe.h"
#include "pn_scale.h"
#include "pn_tape.h"
#include "pn_wav.h"
#include "pn_wind.h"
#include "usbaudio.h"
#define W 640
#define H 480
enum { M_HORN, M_MIC, M_FX }; static const char *const modes[] = {"wind", "taken apart", "synthesis"};
enum { P_MODE, P_MODEL, P_BRIGHT, P_AIRN, P_GROWL, P_VIB, P_SPACE, P_BEND, P_SLUR, P_LEVEL, P_KEY, P_NOTES, P_TUNE, P_BODY, P_SPLIT, P_SOURCE, P_KIND, P_DRONE, P_HALL, P_GATE, P_DRY, P_MPE, P_OUT, P_PORT, P_STEPS, P_FEEDS,
    P_OWN, P_RESYN, P_SYNTH, P_VOC, P_TEX, P_FROM, P_CHORDS, P_RPITCH, P_RFORM, P_RHARM, P_RSUB, P_RSPREAD, P_RBLUR, P_RDETAIL, P_RBREATH, P_RPULL, P_RSPEED,
    P_YWAVE, P_YSHAPE, P_YOCT, P_YCUT, P_YRES, P_YLOUD, P_YBRIGHT, P_YATT, P_YREL, P_YGLIDE, P_YVOICES, P_TSIZE, P_TREACH, P_TPITCH, P_CC1, P_CC2, P_CC3, P_CC4, P_CC5, P_CC6,
    P_YWAVE2, P_YSTEP2, P_YMIX2, P_YFILT, P_YDIRT, P_YDRIVE, P_KEEP, P_HARMONY, P_ARP, P_ORDER, P_WAVE,
    P_MORPH, P_FM, P_RATIO, P_FEEDBACK, P_FOLD, P_SYM, P_GATED, P_FENV, P_FDECAY, P_SOUND, P_ENGINE, P_ENGINE2, P_EATT, P_ESUS, P_EREL, P_FOPEN, P_FSENS, P_FUP, P_FDOWN, P_LEGATO, P_ONLYSLUR, P_PLAYER, P_PHRASE, P_HGLIDE, P_HONLY, P_KEEPS, P_SAVED, P_H1, P_H2, P_H3, P_H4, P_HTAIL, P_HRUB, P_N };
enum { E_NONE, E_RESYN, E_VOC, E_POLY, E_MONO, E_GRAINS }; static const char *const engines[] = {"none", "resynthesis", "vocoder", "polyphonic synth", "mono synth", "grains"};
/* what the notes can be: a tracker that knows doesn't take an overtone, a rumble or a room for a note */
static const struct { const char *name; float lo, hi; int one; } player[] = {{"anything", 0, 0, 0}, {"harmonica", 120, 2400, 0}, {"flute, recorder", 190, 2400, 1}, {"clarinet", 140, 2100, 1}, {"saxophone", 70, 1700, 1}, {"trumpet", 150, 1600, 1}, {"trombone, low brass", 70, 750, 1}, {"a voice", 72, 1150, 1}, {"guitar", 78, 1350, 0}, {"one note, any", 0, 0, 1}};
#define PLAYERS 10
#define SAVED 999
static const struct { const char *name; float lo, hi, step, def; } par[P_N] = {
    {"What plays", 0, 2, 1, 0}, {"Instrument", 0, PW_ALL - 1, 1, 0}, {"Brightness", 0, 1, .02f, .5f}, {"Breath noise", 0, 1, .02f, .25f}, {"Growl", 0, 1, .02f, 0}, {"Vibrato", 0, 1, .02f, .15f}, {"Space", 0, 1, .02f, .25f}, {"Bend range", 1, 48, 1, 2}, {"One note, slurred", 0, 1, 1, 1}, {"Instrument level", 0, 1, .02f, .8f}, {"Key", 0, 11, 1, 0}, {"Notes in the key", 0, PS_SCALES - 1, 1, 0}, {"Tuning", 0, PT_MAX - 1, 1, 0},
    {"Mic: body size", -1, 1, .05f, 0}, {"Mic: tone to breath", 0, 1, .02f, .5f}, {"Mic: own to replaced", 0, 1, .02f, 0}, {"Mic: replaced by", 0, 2, 1, 0}, {"Mic: drone note", 0, 60, 1, 0}, {"Mic: breath hall", 0, 1, .02f, .3f}, {"Mic: gate", 0, 1, .02f, .2f}, {"Mic: straight through", 0, 1, .02f, 0}, {"MPE coming in", 0, 3, 1, 0}, {"Send MIDI", 0, 3, 1, 0}, {"Send it to", 0, 16, 1, 0}, {"New note at each step", 0, 1, 1, 0}, {"Outputs 3-6 to pedals", 0, 1, 1, 1},
    {"Original sound", 0, 1, .02f, .5f}, {"Resynthesis", 0, 1, .02f, .7f}, {"Synth", 0, 1, .02f, .4f}, {"Vocoder", 0, 1, .02f, 0}, {"Grains", 0, 1, .02f, 0}, {"Notes from", 0, 2, 1, 0}, {"Chords too", 0, 1, 1, 1},
    {"Pitch", -24, 24, 1, 0}, {"Formants", -12, 12, 1, 0}, {"Added harmonics", 0, 1, .02f, 0}, {"Octave under", 0, 1, .02f, 0}, {"Spread partials", -1, 1, .05f, 0}, {"Blur", 0, 1, .02f, 0}, {"Detail", 0, 1, .02f, 1}, {"Breath", 0, 1, .02f, .5f}, {"Partials to the key", 0, 1, .02f, 0}, {"Phrase speed", -2, 2, .1f, 1},
    {"Waveform", 0, PY_WAVES - 1, 1, 0}, {"Shape", 0, 1, .02f, .2f}, {"Octave", -2, 2, 1, 0}, {"Filter", 0, 1, .02f, .6f}, {"Resonance", 0, 1, .02f, .2f}, {"Loudness opens it", 0, 1, .02f, .4f}, {"Brightness opens it", 0, 1, .02f, .3f}, {"Attack", 0, 1, .02f, 0}, {"Release", 0, 1, .02f, .25f}, {"Portamento", 0, 1, .02f, 0}, {"Voices", 1, PY_VOICES, 1, PY_VOICES},
    {"Grain length", 0, 1, .02f, .5f}, {"Reach back", 0, 1, .02f, .3f}, {"Grain pitch", 0, PG_PITCHES - 1, 1, 0}, {"CC: loudness", -1, 119, 1, 11}, {"CC: breath noise", -1, 119, 1, 2}, {"CC: brightness", -1, 119, 1, 74}, {"CC: throat", -1, 119, 1, 71}, {"CC: 1st formant, jaw", -1, 119, 1, 16}, {"CC: 2nd formant, tongue", -1, 119, 1, 17},
    {"Second waveform", 0, PY_WAVES - 1, 1, PY_SQUARE}, {"Second, semitones away", -24, 24, 1, 0}, {"Second, how much", 0, 1, .02f, 0}, {"Filter kind", 0, PF_KINDS - 1, 1, 0}, {"Drive kind", 0, PD_KINDS - 1, 1, 0}, {"Drive", 0, 1, .02f, 0}, {"Keep its waveform", 0, 1, 1, 0}, {"Harmony", 0, FH_KINDS - 1, 1, 0}, {"One after another", 0, 16, .25f, 0}, {"In what order", 0, FA_KINDS - 1, 1, 0}, {"Slow wave", .02f, 8, .1f, .15f},
    {"Morph", 0, 1, .02f, 0}, {"FM", 0, 1, .02f, 0}, {"FM ratio", 0, 11, 1, 2}, {"FM feedback", 0, 1, .02f, 0}, {"Fold", 0, 1, .02f, 0}, {"Symmetry", 0, 1, .02f, 0}, {"Low-pass gate", 0, 1, .02f, 0}, {"Envelope opens filter", -1, 1, .05f, 0}, {"Envelope decay", 0, 1, .02f, .4f}, {"Sound", 0, 16, 1, 0}, {"Engine", 1, 5, 1, E_RESYN}, {"Second engine", 0, 5, 1, E_NONE},
    {"Envelope attack", 0, 1, .02f, 0}, {"Envelope sustain", 0, 1, .02f, 0}, {"Envelope release", 0, 1, .02f, .4f}, {"Follower opens filter", -1, 1, .05f, 0}, {"Follower sensitivity", 0, 1, .02f, .5f}, {"Follower slew up", 0, 1, .02f, 0}, {"Follower slew down", 0, 1, .02f, .3f},
    {"Legato", 0, 1, 1, 0}, {"Portamento between", 0, 1, 1, 0}, {"You play", 0, PLAYERS - 1, 1, 0}, {"X records", 0, 1, 1, 0}, {"Instrument portamento", 0, 1, .02f, 0}, {"Instr. portamento between", 0, 1, 1, 0}, {"Save each phrase", 0, 1, 1, 1}, {"Play a saved one", 0, SAVED, 1, 0}, {"Own 1", 0, 1, .02f, .5f}, {"Own 2", 0, 1, .02f, .5f}, {"Own 3", 0, 1, .02f, .5f}, {"Own 4", 0, 1, .02f, .5f}, {"Tail", 0, 1, .02f, .35f}, {"Notes rub together", 0, 1, .02f, .2f}};
/* ready-made sounds for the mic's synthesis: what differs from the usual */
typedef struct { const char *name; struct { uint8_t p; float v; } set[16]; } Sound;
static const Sound sounds[17] = {{"your own", {{0}}},
    {"fold by breath", {{P_RESYN, 0}, {P_SYNTH, .7f}, {P_YWAVE, PY_WEST}, {P_FOLD, .15f}, {P_SYM, .2f}, {P_YCUT, .6f}, {P_YLOUD, .5f}, {P_GATED, .4f}}},
    {"glass", {{P_RESYN, 0}, {P_SYNTH, .7f}, {P_YWAVE, PY_WEST}, {P_FM, .5f}, {P_RATIO, 8}, {P_YCUT, .75f}, {P_YREL, .6f}, {P_GATED, .5f}}},
    {"growl", {{P_RESYN, 0}, {P_SYNTH, .7f}, {P_YWAVE, PY_WEST}, {P_MORPH, .5f}, {P_FOLD, .2f}, {P_FM, .45f}, {P_RATIO, 0}, {P_SYM, .4f}, {P_YCUT, .4f}, {P_YRES, .6f}, {P_YLOUD, .6f}}},
    {"hollow reed", {{P_RESYN, 0}, {P_SYNTH, .7f}, {P_YWAVE, PY_WEST}, {P_MORPH, .25f}, {P_FOLD, .12f}, {P_FM, .2f}, {P_RATIO, 5}, {P_YCUT, .5f}, {P_YRES, .45f}, {P_YBRIGHT, .6f}}},
    {"acid wire", {{P_RESYN, 0}, {P_SYNTH, .7f}, {P_YWAVE, PY_WEST}, {P_MORPH, .75f}, {P_YOCT, -1}, {P_YCUT, .32f}, {P_YRES, .8f}, {P_YDRIVE, .4f}, {P_FENV, .5f}, {P_FDECAY, .45f}, {P_YGLIDE, .25f}, {P_YLOUD, .5f}}},
    {"its own shadow", {{P_OWN, .6f}, {P_RESYN, 0}, {P_SYNTH, .6f}, {P_YWAVE, PY_WEST}, {P_MORPH, 1}, {P_FOLD, .25f}, {P_YOCT, -1}, {P_YCUT, .5f}, {P_YREL, .5f}}},
    {"itself, folded", {{P_RESYN, 0}, {P_SYNTH, .35f}, {P_OWN, .3f}, {P_YWAVE, PY_THRU}, {P_YSHAPE, 0}, {P_FOLD, .45f}, {P_SYM, .3f}, {P_YCUT, .6f}, {P_YRES, .4f}, {P_YLOUD, .5f}}},
    {"low-pass plucks", {{P_RESYN, 0}, {P_SYNTH, .8f}, {P_YWAVE, PY_WEST}, {P_FOLD, .3f}, {P_FM, .25f}, {P_GATED, .9f}, {P_FENV, .4f}, {P_FDECAY, .3f}, {P_YCUT, .45f}, {P_YREL, .55f}, {P_ARP, 5}, {P_HARMONY, FH_TRIAD}}},
    {"warm pad", {{P_RESYN, .3f}, {P_SYNTH, .6f}, {P_YWAVE, PY_WEST}, {P_MORPH, .75f}, {P_YWAVE2, PY_WIDE}, {P_YSHAPE, .4f}, {P_YMIX2, .5f}, {P_YCUT, .42f}, {P_YATT, .55f}, {P_YREL, .7f}, {P_HARMONY, FH_FIFTH}}},
    {"bells from breath", {{P_RESYN, .8f}, {P_SYNTH, .35f}, {P_RSPREAD, .5f}, {P_RBLUR, .55f}, {P_YWAVE, PY_WEST}, {P_FM, .48f}, {P_RATIO, 9}, {P_YREL, .7f}, {P_YCUT, .8f}}},
    {"phase organ", {{P_RESYN, 0}, {P_SYNTH, .7f}, {P_YWAVE, PY_WEST}, {P_MORPH, .3f}, {P_FOLD, .2f}, {P_YFILT, PF_PHASE}, {P_YCUT, .5f}, {P_YRES, .3f}, {P_HARMONY, FH_OCTAVE}, {P_YLOUD, .3f}}},
    {"singing machine", {{P_RESYN, 0}, {P_SYNTH, .8f}, {P_YWAVE, PY_WEST}, {P_MORPH, .75f}, {P_YFILT, PF_MOUTH}, {P_YRES, .5f}, {P_YDRIVE, .2f}}},
    {"robot chord", {{P_RESYN, 0}, {P_SYNTH, 0}, {P_VOC, .9f}, {P_YWAVE, PY_WIDE}, {P_YSHAPE, .5f}, {P_HARMONY, FH_TRIAD}}},
    {"torn metal", {{P_RESYN, .5f}, {P_RSPREAD, .7f}, {P_SYNTH, .3f}, {P_YWAVE, PY_RING}, {P_YSHAPE, .35f}, {P_YDIRT, PD_FOLD}, {P_YDRIVE, .45f}, {P_YFILT, PF_WIDE}, {P_YCUT, .55f}, {P_YRES, .5f}}},
    {"cloud of itself", {{P_OWN, .4f}, {P_RESYN, .5f}, {P_RBLUR, .7f}, {P_RHARM, .5f}, {P_SYNTH, 0}, {P_TEX, .7f}, {P_TPITCH, PG_STACK}, {P_TREACH, .6f}}},
    {"crushed bass", {{P_RESYN, 0}, {P_SYNTH, .8f}, {P_YWAVE, PY_WEST}, {P_MORPH, .5f}, {P_YOCT, -2}, {P_YDIRT, PD_CRUSH}, {P_YDRIVE, .5f}, {P_FOLD, .2f}, {P_YCUT, .5f}, {P_YRES, .3f}, {P_FENV, .3f}}}};
static _Atomic float val[P_N]; static float g(int i) { return atomic_load_explicit(&val[i], memory_order_relaxed); }
static _Atomic float stick[4]; static atomic_int frozen, panic_, run = 1;
static PwSynth syn; static Fx fx; static Tape tape; static float mic_in[8192], mic_l[8192], mic_r[8192], mic_f[PN_FEEDS][8192], feed_now[PN_FEEDS][4096]; static atomic_uint in_w, out_w; static unsigned out_r; static sem_t go; static atomic_uint late;
static _Atomic float m_in, m_out, m_load; static struct { uint8_t b[3], n, dm; } evq[512]; static atomic_uint ev_w, ev_r; static _Atomic float h_hz[PN_VOICES], h_val[PM_CCS], h_form[2], h_band[64]; static atomic_uint m_on; static atomic_int phrase_go, phrase_is; static _Atomic float phrase_s;
static pthread_mutex_t evm = PTHREAD_MUTEX_INITIALIZER, txm = PTHREAD_MUTEX_INITIALIZER;
static void ev_put(const uint8_t *b, int n, int dm) { pthread_mutex_lock(&evm); unsigned w = atomic_load(&ev_w); if (w - atomic_load(&ev_r) < 512) { memcpy(evq[w & 511].b, b, n); evq[w & 511].n = n, evq[w & 511].dm = dm; atomic_store(&ev_w, w + 1); } pthread_mutex_unlock(&evm); }
/* out: to one port by name, or to all but the one that is playing, so nothing goes back where it came from */
enum { S_OFF, S_MPE, S_ONE, S_CHORDS }; static atomic_int to_dev = -1, from_dev = -1; static char to_name[40]; static PnMpe mpe;
static atomic_uint dm48;           /* a bit for each port that is a DM48X: it never says it sends a channel for each hole */
static int is_dm(int dev) { return dev >= 0 && dev < 32 && atomic_load(&dm48) >> dev & 1; }
static int how(int dm) { int h = g(P_MPE); return h == PZ_AUTO && dm ? PZ_EACH : h; }
static void tx(void *u, const uint8_t *m, int n) { (void)u; int d = atomic_load(&to_dev); if (d >= 0) midi_send_to(d, m, n); else if (d == -1) { int f = (int)g(P_MODE) == M_HORN ? atomic_load(&from_dev) : -1; midi_send_except(f, m, n); } }
static void to_port(void *u, int a, int b, int c) { uint8_t m[3] = {a, b, c < 0 ? 0 : c}; tx(u, m, c < 0 ? 2 : 3); }
/* the notes that play the synthesis effect, when MIDI does: a slot each, bent and tuned */
static _Atomic float play_hz[PY_VOICES]; static atomic_uint play_hit; static atomic_int play_clear;
static void played(int hw, const uint8_t *m, int n)
{
    static struct { int on, ch, note; unsigned t; } k[PY_VOICES]; static PnZone z; static float bend[16]; static int first = 1; static unsigned t; if (first) pz_init(&z), first = 0;
    int hi = m[0] & 0xf0, c = m[0] & 15; if (atomic_exchange(&play_clear, 0)) memset(k, 0, sizeof k), pz_quiet(&z); if (n < 3) return;
    if (hi == 0x90 && m[2]) { if (pz_note(&z, c, m[1], 1) > 0) bend[0] = 0; int b = -1; for (int i = 0; i < PY_VOICES; i++) if (k[i].on && k[i].ch == c && k[i].note == m[1]) b = i; for (int i = 0; i < PY_VOICES && b < 0; i++) if (!k[i].on) b = i; if (b < 0) { b = 0; for (int i = 1; i < PY_VOICES; i++) if (k[i].t < k[b].t) b = i; } k[b].on = 1; k[b].ch = c; k[b].note = m[1]; k[b].t = ++t; atomic_fetch_or(&play_hit, 1u << b); }
    else if (hi == 0x80 || hi == 0x90) { pz_note(&z, c, m[1], 0); for (int i = 0; i < PY_VOICES; i++) if (k[i].ch == c && k[i].note == m[1]) k[i].on = 0; }
    else if (hi == 0xe0) bend[c] = ((m[1] | m[2] << 7) - 8192) / 8192.f;
    else if (hi == 0xb0) { if (pz_cc(&z, c, m[1], m[2])) return; if (m[1] == 120 || m[1] == 123) memset(k, 0, sizeof k), pz_quiet(&z); } else return;
    float tune[12]; pt_get(g(P_TUNE), g(P_KEY), tune);
    for (int i = 0; i < PY_VOICES; i++) { float x = 0; if (k[i].on) { int a = k[i].ch, b = pz_master(&z, hw, a); x = k[i].note + tune[k[i].note % 12] + bend[a] * pz_range(&z, hw, a, g(P_BEND)) + (b >= 0 && b != a ? bend[b] * pz_range(&z, hw, b, g(P_BEND)) : 0); x = 440 * powf(2, (x - 69) / 12); } atomic_store(&play_hz[i], x); }
}
/* any of the effect's settings can be moved by something heard in the sound: which, and how far (of its whole range) */
enum { MV_NONE, MV_LOUD, MV_BREATH, MV_BRIGHT, MV_THROAT, MV_JAW, MV_TONGUE, MV_NOTE, MV_WAVE, MV_HOLLOW, MV_ROUGH, MV_FOLLOW, MV_N }; static const char *const movers[MV_N] = {"nothing", "loudness", "breath noise", "brightness", "throat", "jaw (1st formant)", "tongue (2nd formant)", "how high the note is", "a slow wave", "hollowness", "roughness, growl", "the envelope follower"};
static atomic_int mv_by[P_N]; static _Atomic float mv_far[P_N];
static int movable(int i) { return (i >= P_OWN && i <= P_TEX) || (i >= P_RPITCH && i <= P_RSPEED) || i == P_YSHAPE || (i >= P_YCUT && i <= P_YGLIDE) || i == P_TSIZE || i == P_TREACH || i == P_YSTEP2 || i == P_YMIX2 || i == P_YDRIVE || i == P_ARP || i == P_WAVE || i == P_MORPH || i == P_FM || (i >= P_FEEDBACK && i <= P_FDECAY) || i == P_EATT || i == P_ESUS || i == P_EREL || i == P_FOPEN; }
static float gm(int i)
{
    int by = atomic_load_explicit(&mv_by[i], memory_order_relaxed); float v = g(i), x; if (by == MV_NONE) return v;
    if (by == MV_LOUD) { x = (20 * log10f(atomic_load(&fx.loud) + 1e-6f) + 48) / 42; x = x < 0 ? 0 : x > 1 ? 1 : x; } else if (by == MV_BRIGHT) x = atomic_load(&fx.bright); else if (by == MV_HOLLOW) x = atomic_load(&fx.hollow); else if (by == MV_FOLLOW) x = atomic_load(&fx.follow); else if (by == MV_ROUGH) x = atomic_load(&fx.rough); else if (by == MV_NOTE) { x = log2f(atomic_load(&fx.last) / 82.4f) / 4; x = x < 0 ? 0 : x > 1 ? 1 : x; } else if (by == MV_WAVE) x = .5f + .5f * sinf(6.2831853f * atomic_load(&fx.slow)); else x = atomic_load(&h_val[by - 1]);
    v += x * atomic_load(&mv_far[i]) * (par[i].hi - par[i].lo); return v < par[i].lo ? par[i].lo : v > par[i].hi ? par[i].hi : v;
}
/* the effect's settings, the same for both of its threads */
static int layer_of(int e) { return e == E_RESYN ? P_RESYN : e == E_VOC ? P_VOC : e == E_GRAINS ? P_TEX : e == E_NONE ? -1 : P_SYNTH; }
static int runs(int layer) { return layer_of(g(P_ENGINE)) == layer || layer_of(g(P_ENGINE2)) == layer; }         /* two at most, so that there is time for them */
static int mono(void) { int a = g(P_ENGINE), b = g(P_ENGINE2); return (a == E_MONO || b == E_MONO) && a != E_POLY && b != E_POLY; }
static const float ratios[12] = {.5f, 2.f / 3, 1, 1.5f, 2, 2.5f, 3, 3.5f, 4, 5.07f, 7, 9};
static void fx_params(FxParams *p)
{
    float st[4]; for (int i = 0; i < 4; i++) st[i] = atomic_load(&stick[i]); float gt = g(P_GATE), sh = gm(P_YSHAPE) + .5f * st[2], cu = gm(P_YCUT) + .4f * st[3], ha = gm(P_RHARM) + (st[1] > 0 ? st[1] : 0);
    *p = (FxParams){.own = gm(P_OWN), .resyn = gm(P_RESYN), .synth = gm(P_SYNTH), .voc = gm(P_VOC), .from = g(P_FROM), .chords = g(P_CHORDS) > .5f && !player[(int)g(P_PLAYER)].one, .lo = player[(int)g(P_PLAYER)].lo, .hi = player[(int)g(P_PLAYER)].hi, .gate = .001f + gt * gt * .1f, .freeze = atomic_load(&frozen), .harmony = g(P_HARMONY), .keep = g(P_KEEP) > .5f, .arp = gm(P_ARP), .order = g(P_ORDER), .wave = gm(P_WAVE), .sens = g(P_FSENS), .up = g(P_FUP), .down = g(P_FDOWN),
        .R = {.pitch = gm(P_RPITCH), .formant = gm(P_RFORM) + 12 * st[0], .speed = gm(P_RSPEED), .spread = gm(P_RSPREAD), .blur = gm(P_RBLUR), .detail = gm(P_RDETAIL), .breath = 2 * gm(P_RBREATH), .harm = ha > 1 ? 1 : ha, .sub = gm(P_RSUB), .pull = gm(P_RPULL), .scale = g(P_NOTES), .key = g(P_KEY)},
        .Y = {.wave = g(P_YWAVE), .octave = g(P_YOCT), .shape = sh < 0 ? 0 : sh > 1 ? 1 : sh, .cutoff = cu < 0 ? 0 : cu > 1 ? 1 : cu, .res = gm(P_YRES), .loud = gm(P_YLOUD), .bright = gm(P_YBRIGHT), .attack = gm(P_YATT), .release = gm(P_YREL), .glide = gm(P_YGLIDE), .voices = g(P_YVOICES), .wave2 = g(P_YWAVE2), .step2 = gm(P_YSTEP2), .mix2 = gm(P_YMIX2), .filter = g(P_YFILT), .dirt = g(P_YDIRT), .drive = gm(P_YDRIVE), .morph = gm(P_MORPH), .fm = gm(P_FM), .ratio = ratios[(int)g(P_RATIO)], .feedback = gm(P_FEEDBACK), .fold = gm(P_FOLD), .symmetry = gm(P_SYM), .gate = gm(P_GATED), .env = gm(P_FENV), .decay = gm(P_FDECAY), .attack2 = gm(P_EATT), .sustain = gm(P_ESUS), .release2 = gm(P_EREL), .legato = g(P_LEGATO) > .5f, .onlyslur = g(P_ONLYSLUR) > .5f, .open = gm(P_FOPEN)},
        .G = {.amount = gm(P_TEX), .size = gm(P_TSIZE), .reach = gm(P_TREACH), .pitch = g(P_TPITCH)}};
    if (!runs(P_RESYN)) p->resyn = 0; if (!runs(P_VOC)) p->voc = 0; if (!runs(P_SYNTH)) p->synth = 0; if (!runs(P_TEX)) p->G.amount = 0;        /* what isn't chosen isn't run */
    if (mono()) p->Y.voices = 1; if (mono() && !p->resyn && !p->voc) p->chords = 0;
    int asks = p->resyn > 0 || ((p->voc > 0 || p->synth > 0) && (p->from == FX_HEARD || p->Y.wave == PY_SOURCE || p->Y.wave2 == PY_SOURCE || p->Y.morph > .74f)); for (int i = 0; i < P_N && !asks; i++) { int by = atomic_load(&mv_by[i]); asks = by == MV_NOTE || by == MV_HOLLOW; } p->deaf = !asks && g(P_OUT) < .5f;
    pt_get(g(P_TUNE), g(P_KEY), p->R.tune);
    if (p->from == FX_PLAYED) { p->nplay = PY_VOICES; for (int i = 0; i < PY_VOICES; i++) p->play[i] = atomic_load(&play_hz[i]), p->vol[i] = p->play[i] > 0; }
    if (p->from == FX_DRONE) { float d = g(P_DRONE); p->nplay = 1; p->play[0] = 440 * powf(2, ((d < 1 ? 13 : d) + 23 - 69) / 12); p->vol[0] = 1; }
}
/* on brickio's reader thread, as the bytes arrive */
static struct { uint8_t st, d[2]; int nd, sx; } rp[48]; static PsHeld snapped;
static void raw(int dev, const uint8_t *b, int n, uint64_t t, void *u)
{
    (void)t; (void)u; if (dev < 0 || dev >= 48 || (int)g(P_MODE) == M_MIC) return;
    for (int i = 0; i < n; i++) { uint8_t x = b[i]; if (x >= 0xf8) continue;
        if (x & 0x80) { rp[dev].sx = x == 0xf0; rp[dev].st = x < 0xf0 ? x : 0; rp[dev].nd = 0; continue; }
        if (rp[dev].sx || !rp[dev].st) continue;
        rp[dev].d[rp[dev].nd++] = x; int need = (rp[dev].st & 0xe0) == 0xc0 ? 1 : 2; if (rp[dev].nd < need) continue;
        uint8_t m[3] = {rp[dev].st, rp[dev].d[0], need > 1 ? rp[dev].d[1] : 0}; rp[dev].nd = 0; if ((int)g(P_MODE) == M_FX) { atomic_store(&m_on, SDL_GetTicks()); played(how(is_dm(dev)), m, need + 1); continue; }
        atomic_store(&from_dev, dev); atomic_store(&m_on, SDL_GetTicks()); if (!ps_midi(&snapped, g(P_NOTES), g(P_KEY), m, need + 1)) continue;
        ev_put(m, need + 1, is_dm(dev));
        int s = g(P_OUT); if (s == S_MPE) { pthread_mutex_lock(&txm); pt_get(g(P_TUNE), g(P_KEY), mpe.tune); pe_in(&mpe, how(is_dm(dev)), g(P_BEND), m, need + 1, tx, 0); pthread_mutex_unlock(&txm); } else if (s >= S_ONE) tx(0, m, need + 1); }
}
static void ftz(void) {
#if defined(__aarch64__)
    uint64_t f; __asm__ volatile("mrs %0, fpcr" : "=r"(f)); __asm__ volatile("msr fpcr, %0" : : "r"(f | 1u << 24));
#endif
}
static void *worker(void *u)
{
    (void)u; ftz(); struct sched_param sp = {60}; pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp); Pn *s = malloc(pn_size()); pn_init(s); Pm mo; pm_init(&mo); PmParams op; pm_defaults(&op, PM_MPE); int sent = 0; static float in[512], l[512], r[512], fd[PN_FEEDS][512]; float *const fp[PN_FEEDS] = {fd[0], fd[1], fd[2], fd[3]}; unsigned rd = 0; int was = -1;
    while (atomic_load(&run)) { sem_wait(&go); unsigned w = atomic_load(&in_w); if (w - rd < 512) continue; if (w - rd > 4096) rd = w - 512, atomic_fetch_add(&late, 1);
        for (int i = 0; i < 512; i++) in[i] = mic_in[(rd + i) & 8191]; rd += 512; int mode = g(P_MODE);
        if (mode == M_HORN) { if (was > 0) { if (sent) pm_off(&mo, &op, to_port, 0); sent = 0; pn_panic(s); } was = mode; atomic_store(&out_w, atomic_load(&out_w) + 512); continue; }
        if (atomic_load(&panic_) & 2) { atomic_fetch_and(&panic_, ~2); pn_panic(s); pr_quiet(&fx.pr); if (sent) pm_off(&mo, &op, to_port, 0); }
        int so = g(P_OUT); if (so != sent) { if (sent) pm_off(&mo, &op, to_port, 0); pm_init(&mo); pm_defaults(&op, so == S_ONE ? PM_MONO : so == S_CHORDS ? PM_CHORD : PM_MPE); sent = so; }
        was = mode; op.steps = g(P_STEPS) > .5f; op.cc_volume = g(P_CC1); op.cc_breath = g(P_CC2); op.cc_bright = g(P_CC3); op.cc_throat = g(P_CC4); op.cc_jaw = g(P_CC5); op.cc_tongue = g(P_CC6); float dn = g(P_DRONE), gt = g(P_GATE);
        PnParams p = {.body = g(P_BODY) + atomic_load(&stick[0]), .air = g(P_SPLIT) + .5f * atomic_load(&stick[1]), .source = g(P_SOURCE) + atomic_load(&stick[2]), .kind = g(P_KIND), .drone = dn > 0 ? 440 * powf(2, (dn + 23 - 69) / 12) : 0, .hall = g(P_HALL), .gate = gt * gt * .1f, .freeze = atomic_load(&frozen), .listen = mode == M_FX}; if (mode == M_FX) p.gate = .001f + p.gate;
        p.body = p.body < -1 ? -1 : p.body > 1 ? 1 : p.body; pn_process(s, &p, in, l, r, fp, 512); PnHeard hd = *pn_heard(s);
        if (mode == M_FX) { FxParams f; fx_params(&f); while (atomic_load(&phrase_go) > 0) { atomic_fetch_sub(&phrase_go, 1); pr_next(&fx.pr); } fx_listen(&fx, &f, s, rd); atomic_store(&phrase_is, fx.pr.state); atomic_store(&phrase_s, pr_seconds(&fx.pr));
            hd.n = 0; for (int i = 0; i < PN_VOICES; i++) { hd.hz[i] = hd.level > 0 ? atomic_load(&fx.note[i]) : 0; hd.amp[i] = atomic_load(&fx.vol[i]); hd.n += hd.hz[i] > 0; } }        /* from the quick ears */
        if (sent) pm_tick(&mo, &op, &hd, to_port, 0);
        { float v[64]; static float vol; for (int i = 0; i < PN_VOICES; i++) atomic_store(&h_hz[i], hd.hz[i]); Pm show = {.vol = vol}; pm_values(&show, &hd, v); v[0] = hd.level > 0 ? (20 * log10f(hd.level) + 48) / 42 : 0; v[0] = v[0] < 0 ? 0 : v[0] > 1 ? 1 : v[0]; vol = v[0]; for (int i = 0; i < PM_CCS; i++) atomic_store(&h_val[i], v[i]); for (int i = 0; i < 2; i++) atomic_store(&h_form[i], hd.form[i]); pn_bands(s, v, 64, 80, 8000); for (int i = 0; i < 64; i++) atomic_store(&h_band[i], v[i]); }
        unsigned o = atomic_load(&out_w); for (int i = 0; i < 512; i++) mic_l[(o + i) & 8191] = l[i], mic_r[(o + i) & 8191] = r[i]; for (int k = 0; k < PN_FEEDS; k++) for (int i = 0; i < 512; i++) mic_f[k][(o + i) & 8191] = fd[k][i]; atomic_store(&out_w, o + 512); }
    free(s); return NULL;
}
static void process(const float *in, float *out, int n, int have, void *ud)
{
    (void)ud; static int first = 1; if (first) ftz(), first = 0; if (n > 4096) n = 4096; uint64_t t0 = perf_audio_begin(n); struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); static float l[4096], r[4096]; memset(l, 0, n * 4); memset(r, 0, n * 4);
    int mode = g(P_MODE); static int was = -1; if (mode != was) { pw_off(&syn); fx_quiet(&fx); was = mode; }
    static int dm;             /* the port that played the last note */
    PwParams p = {.model = g(P_MODEL), .bright = g(P_BRIGHT) + (mode == M_HORN ? .4f * atomic_load(&stick[1]) : 0), .air = g(P_AIRN), .growl = g(P_GROWL) + (mode == M_HORN && atomic_load(&stick[3]) > 0 ? atomic_load(&stick[3]) : 0), .vibrato = g(P_VIB) + (mode == M_HORN && atomic_load(&stick[2]) > 0 ? atomic_load(&stick[2]) : 0), .space = g(P_SPACE), .bend_range = g(P_BEND), .mpe = how(dm), .mono = mode == M_HORN && g(P_SLUR) > .5f, .level = g(P_LEVEL), .glide = g(P_HGLIDE) > 0 ? py_slide(g(P_HGLIDE)) : 0, .onlyslur = g(P_HONLY) > .5f, .own = {g(P_H1) + (mode == M_HORN ? .5f * atomic_load(&stick[0]) : 0), g(P_H2), g(P_H3), g(P_H4)}, .tail = g(P_HTAIL), .rub = g(P_HRUB)};
    if (mode == M_HORN) pt_get(g(P_TUNE), g(P_KEY), p.tune);       /* from the mic the pitch is the player's own */
    if (atomic_load(&panic_) & 1) { atomic_fetch_and(&panic_, ~1); pw_off(&syn); fx_quiet(&fx); }
    { unsigned a = atomic_load(&ev_r), b = atomic_load(&ev_w); for (; a != b; a++) if (mode == M_HORN) { PwParams q = p; int d = evq[a & 511].dm; const uint8_t *m = evq[a & 511].b; q.mpe = how(d); if ((m[0] & 0xf0) == 0x90 && m[2]) dm = d, p.mpe = q.mpe; pw_midi(&syn, &q, m, evq[a & 511].n); } atomic_store(&ev_r, a); }
    if (mode == M_HORN) pw_process(&syn, &p, l, r, n);
    static int slot; float pk = 0, po = 0, dry = mode == M_MIC ? g(P_DRY) : 0; static float x1[4096]; unsigned w = atomic_load(&in_w); for (int i = 0; i < n; i++) { float x = have ? .5f * (in[2 * i] + in[2 * i + 1]) : 0; x1[i] = x; } tp_run(&tape, x1, n); for (int i = 0; i < n; i++) { float x = x1[i]; mic_in[(w + i) & 8191] = x; if (fabsf(x) > pk) pk = fabsf(x); if (mode) l[i] += x * dry, r[i] += x * dry; } atomic_store(&in_w, w + n);
    slot += n; while (slot >= 512) slot -= 512, sem_post(&go);
    memset(feed_now, 0, sizeof feed_now);
    if (mode == M_FX) { FxParams f; fx_params(&f); f.struck = atomic_exchange(&play_hit, 0); float *const fd[FX_FEEDS] = {feed_now[PN_BREATH], feed_now[PN_TONE], feed_now[PN_REPL], feed_now[PN_DRY]}; atomic_store(&fx.at, w); fx_play(&fx, &f, x1, l, r, fd, n);       /* outputs 3 to 6: resynthesis, synth, vocoder, the sound itself */
        for (int i = 0; i < n; i++) { float a = fabsf(l[i]), b = fabsf(r[i]); if (a > .7f) l[i] = copysignf(.7f + .3f * tanhf((a - .7f) / .3f), l[i]); if (b > .7f) r[i] = copysignf(.7f + .3f * tanhf((b - .7f) / .3f), r[i]); } }
    static int primed; if (mode == M_MIC) { unsigned o = atomic_load(&out_w); int wait = o - out_r;       /* one piece kept in hand: the worker has a whole piece's time */
        if (wait > 512 * 6) out_r = o - 512 - n, wait = 512 + n;
        if (!primed) primed = wait >= 512 + n; else if (wait < n) primed = 0, atomic_fetch_add(&late, 1);
        if (primed) { for (int i = 0; i < n; i++) { unsigned q = (out_r + i) & 8191; l[i] += mic_l[q], r[i] += mic_r[q]; for (int k = 0; k < PN_FEEDS; k++) feed_now[k][i] = mic_f[k][q]; } out_r += n; } }
    else out_r = atomic_load(&out_w), primed = 0;
    for (int i = 0; i < n; i++) { out[2 * i] = l[i] > 1 ? 1 : l[i] < -1 ? -1 : l[i]; out[2 * i + 1] = r[i] > 1 ? 1 : r[i] < -1 ? -1 : r[i]; if (fabsf(l[i]) > po) po = fabsf(l[i]); }
    float a = atomic_load(&m_in), b = atomic_load(&m_out); atomic_store(&m_in, pk > a ? pk : a * .97f); atomic_store(&m_out, po > b ? po : b * .97f); perf_audio_end(t0);
    { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); double used = (t.tv_sec - ts.tv_sec) + (t.tv_nsec - ts.tv_nsec) * 1e-9; float x = (float)(used * 48000 / n), y = atomic_load(&m_load); atomic_store(&m_load, x > y ? x : y + (x - y) * .004f); }
}
/* every channel of the interface: 1-2 the mix, then a mono feed each for pedals. Taken apart: 3 breath, 4 tone, 5 the replacement, 6 the mic as it came (in time with the rest) */
static float *sound; static long sound_n;       /* PN_SOUND: tests, a recording in place of the mic */
static atomic_int in_pair, out_pair;            /* chosen in the audio pop-up: the mic's two channels, and where the mix starts */
static void process_mc(const float *in, int ic, float *out, int oc, int n, int have, void *ud)
{
    int ip = 2 * atomic_load(&in_pair), op = 2 * atomic_load(&out_pair); if (ip >= ic) ip = 0; if (op >= oc) op = 0;
    static float a[8192], b[8192]; if (n > 4096) n = 4096; for (int i = 0; i < n; i++) a[2 * i] = have && ic > 0 ? in[i * ic + ip] : 0, a[2 * i + 1] = have && ip + 1 < ic ? in[i * ic + ip + 1] : a[2 * i];
    if (sound) { static long at; for (int i = 0; i < n; i++) a[2 * i] = a[2 * i + 1] = sound[at++ % sound_n]; have = 1; }
    process(a, b, n, have, ud); static const int src[4] = {PN_BREATH, PN_TONE, PN_REPL, PN_DRY}; int fe = g(P_FEEDS) > .5f;
    for (int i = 0; i < n; i++) for (int c = 0; c < oc; c++) { float x = oc == 1 ? .5f * (b[2 * i] + b[2 * i + 1]) : c < 2 ? b[2 * i + c] : c < 6 && fe ? feed_now[src[c - 2]][i] : 0; out[i * oc + (c + op) % oc] = x > 1 ? 1 : x < -1 ? -1 : x; }
}
static void opened(int f, const char *d) { perf_audio_open(48000, f, d); }
/* the interface: gone from USB, or back; and what the kernel has to say about it, for the log */
static char usb_name[64]; static int usb_gone;
static void kernel_says(void)
{
    static char b[1 << 16]; int n = klogctl(3, b, sizeof b - 1), k = 0; char *l[40]; static const char *const of[] = {"usb", "hci", "snd", "current", "vbus", "axp", "otg", "typec", "type-c", "charg"}; if (n <= 0) { perf_log("KERNEL", "its messages can't be read"); return; } b[n] = 0;
    for (char *p = strtok(b, "\n"); p; p = strtok(NULL, "\n")) for (int i = 0; i < 10; i++) if (strcasestr(p, of[i])) { l[k++ % 40] = p; break; }
    for (int i = k > 40 ? k - 40 : 0; i < k; i++) perf_log("KERNEL", "%.180s", l[i % 40]);
}
/* where each USB sound card is plugged in: "1-1" is a port of the Brick's own, "1-1.2" one of a hub in it */
static void usb_where(void)
{
    for (int c = 0; c < 8; c++) {
        char p[64], at[PATH_MAX], q[PATH_MAX + 32], v[3][24] = {"?", "?", "?"}; static const char *const f[3] = {"speed", "bMaxPower", "bmAttributes"}; snprintf(p, sizeof p, "/sys/class/sound/card%d/device", c); if (!realpath(p, at) || !strstr(at, "/usb")) continue;
        char *e = strrchr(at, '/'); if (e && strchr(e, ':')) *e = 0; e = strrchr(at, '/'); if (!e) continue;
        for (int i = 0; i < 3; i++) { snprintf(q, sizeof q, "%s/%s", at, f[i]); FILE *h = fopen(q, "r"); if (h) { if (fscanf(h, "%23s", v[i]) != 1) strcpy(v[i], "?"); fclose(h); } }
        perf_log("USB", "card %d is at %s (%s), %s Mbit/s, asks for %s, attributes %s", c, e + 1, strchr(e, '.') ? "through a hub" : "straight into the Brick", v[0], v[1], v[2]);
    }
}
static int usb_watch(const char *key, const char *name, int aut)      /* 1: it has just gone, 2: it is back, 3: there for the first time */
{
    if (key[0]) { int was = usb_gone, first = !usb_name[0]; usb_gone = 0; snprintf(usb_name, sizeof usb_name, "%.*s", (int)strcspn(name, ","), name); return was ? 2 : first ? 3 : 0; }
    if (!usb_name[0] || usb_gone) return 0; if (!aut) { usb_name[0] = 0; return 0; }         /* another one was chosen */
    usb_gone = 1; return 1;
}
/* ------------------------------------------------------------ screen (as Switchboard's) */
static SDL_Window *win; static SDL_Renderer *ren; static SDL_Texture *tex; static uint32_t fb[W * H]; static int reset;
static void make_screen(int r) { if (tex) SDL_DestroyTexture(tex), tex = NULL; if (r) { if (ren) SDL_DestroyRenderer(ren); ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED); if (!ren) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE); } SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1"); tex = ren ? SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, W, H) : NULL; if (tex) SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_NONE); }
static void wake(void) { const char *c = getenv("SK_SCREEN_WAKE"); if (!c || !*c) return; pid_t p = fork(); if (!p) { if (!fork()) { execl("/bin/sh", "sh", c, (char *)NULL); _exit(127); } _exit(0); } if (p > 0) waitpid(p, NULL, 0); }
/* only what was drawn again goes to the screen: rows y0 to y1. Nothing: the screen is left as it is, but for once a second */
static int all = 1, up0, up1; static void touched(int a, int b) { if (up1 <= up0) up0 = a, up1 = b; else { if (a < up0) up0 = a; if (b > up1) up1 = b; } }
static void present(void) { static int f, idle; if (reset) make_screen(reset == 2), reset = 0, all = 1; if (all) up0 = 0, up1 = H; if (up1 <= up0 && f > 120 && ++idle < 50) return; idle = 0; all = 0; for (int i = W * up0; i < W * up1; i++) fb[i] |= 0xff000000u; SDL_Rect r = {0, up0, W, up1 - up0}; int bad = !tex || (up1 > up0 && SDL_UpdateTexture(tex, &r, fb + W * up0, W * 4) < 0); up0 = up1 = 0; if (ren) { SDL_RenderClear(ren); if (tex) bad |= SDL_RenderCopy(ren, tex, NULL, NULL) < 0; SDL_RenderPresent(ren); } if (bad && f % 60 == 59) make_screen(1), all = 1; if (++f == 10) wake(); if (f == 85 && getenv("SK_SCREEN_WAKE")) make_screen(1), all = 1; }
#define BG 0x12181b
#define PAN 0x1d272b
#define INK 0xe6ecea
#define DIM 0x86969a
#define ACC 0x64c8b4
#define HOT 0xf08c5a
static void txt(int x, int y, const char *s, uint32_t c) { gfx_text(x, y, s, c, FONT_SMALL); }
/* what each area shows, a page at a time */
typedef struct { const char *name; int8_t row[24]; } Page;
#define END -1
#define MIDI_ROWS {P_OUT, P_PORT, P_STEPS, P_CC1, P_CC2, P_CC3, P_CC4, P_CC5, P_CC6, END}
static const Page pages[3][9] = {
    {{"SOUND", {P_MODEL, P_H1, P_H2, P_H3, P_H4, P_HTAIL, P_HRUB, P_BRIGHT, P_AIRN, P_GROWL, P_VIB, P_SPACE, P_LEVEL, P_SLUR, P_HGLIDE, P_HONLY, END}}, {"SCALE", {P_KEY, P_NOTES, P_TUNE, END}}, {"MIDI", {P_MPE, P_BEND, P_OUT, P_PORT, END}}},
    {{"SOUND", {P_MODE, P_BODY, P_SPLIT, P_SOURCE, P_KIND, P_DRONE, P_HALL, END}}, {"MIDI", MIDI_ROWS}, {"SETUP", {P_SAVED, P_KEEPS, P_GATE, P_DRY, P_FEEDS, END}}},
    {{"MIX", {P_MODE, P_SOUND, P_ENGINE, P_ENGINE2, P_OWN, P_RESYN, P_SYNTH, P_VOC, P_TEX, END}}, {"NOTES", {P_FROM, P_PLAYER, P_CHORDS, P_YGLIDE, P_ONLYSLUR, P_LEGATO, P_DRONE, P_HARMONY, P_ARP, P_ORDER, P_KEY, P_NOTES, P_TUNE, END}}, {"RESYNTH", {P_RPITCH, P_RFORM, P_RHARM, P_RSUB, P_RSPREAD, P_RBLUR, P_RDETAIL, P_RBREATH, P_RSPEED, P_RPULL, P_KEY, P_NOTES, P_TUNE, END}},
     {"OSC", {P_YWAVE, P_MORPH, P_FM, P_RATIO, P_FEEDBACK, P_YSHAPE, P_FOLD, P_SYM, P_KEEP, P_YOCT, P_YWAVE2, P_YSTEP2, P_YMIX2, P_YVOICES, END}}, {"FILTER", {P_YDIRT, P_YDRIVE, P_YFILT, P_YCUT, P_YRES, P_YLOUD, P_YBRIGHT, P_GATED, P_YATT, P_YREL, P_WAVE, END}}, {"ENV", {P_FENV, P_EATT, P_FDECAY, P_ESUS, P_EREL, P_FOPEN, P_FSENS, P_FUP, P_FDOWN, END}}, {"GRAINS", {P_TSIZE, P_TREACH, P_TPITCH, END}}, {"MIDI", MIDI_ROWS}, {"SETUP", {P_SAVED, P_KEEPS, P_PHRASE, P_GATE, P_MPE, P_BEND, P_FEEDS, END}}}};
/* the phrases kept, as files in phrases/: the sound as it came in, and beside it the settings it was played with */
static char (*phr)[64]; static int nphr; static atomic_int phr_busy, phr_done; static char phr_name[64];
static int by_name(const void *a, const void *b) { return strcasecmp(a, b); }
static void phr_scan(void)
{
    if (!phr) phr = malloc(SAVED * sizeof *phr); nphr = 0; DIR *d = phr ? opendir("phrases") : NULL; if (!d) return;
    for (struct dirent *e; (e = readdir(d)) && nphr < SAVED;) { int l = strlen(e->d_name); if (l > 4 && l < 64 && e->d_name[0] != '.' && !strcasecmp(e->d_name + l - 4, ".wav")) strcpy(phr[nphr++], e->d_name); }
    closedir(d); qsort(phr, nphr, sizeof *phr, by_name);
}
/* the resynthesis can keep a phrase as partials, to slow it down or turn it round; else it is the sound that is kept, and every engine hears it */
static int lev(int layer);
static int by_partials(void) { return (int)g(P_MODE) == M_FX && g(P_PHRASE) > .5f && lev(P_RESYN); }
static int page[3], curs[3][9], last_mic = M_FX;
/* the page as it is now: a wind instrument has none of the electronic ones' settings, and those not all of them */
static const Page *here(void)
{
    static Page p; int m = g(P_MODE), x = (int)g(P_MODEL) - PW_MODELS, n = 0; const Page *q = &pages[m][page[m]]; if (m != M_HORN || page[m]) return q;
    p.name = q->name; for (int i = 0; q->row[i] != END; i++) { int k = q->row[i]; if (k >= P_H1 && k <= P_HRUB && (x < 0 || (k <= P_H4 && !px_kind[x].set[k - P_H1].name))) continue; p.row[n++] = k; } p.row[n] = END; if (curs[m][page[m]] >= n) curs[m][page[m]] = n - 1; return &p;
}
static int has(int m, int i)           /* the pages of engines that aren't running are left out */
{
    const char *n = pages[m][i].name; if (m != M_FX) return 1; if (!strcmp(n, "RESYNTH")) return runs(P_RESYN); if (!strcmp(n, "GRAINS")) return runs(P_TEX); if (!strcmp(n, "OSC")) return runs(P_SYNTH) || runs(P_VOC); return strcmp(n, "FILTER") ? 1 : runs(P_SYNTH);
}
static int rows(const Page *p) { int n = 0; while (p->row[n] != END) n++; return n; }
static char note[96]; static Uint32 note_t; static void say(const char *s) { snprintf(note, sizeof note, "%s", s); note_t = SDL_GetTicks(); }
static void nname(float hz, char *o) { static const char *const nn[] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"}; float n = 69 + 12 * log2f(hz / 440); int k = lrintf(n); sprintf(o, "%s%d %+d", nn[((k % 12) + 12) % 12], k / 12 - 1, (int)lrintf((n - k) * 100)); }
static void meter(int x, int y, const char *s, float v, uint32_t c) { txt(x, y, s, DIM); gfx_fill(x + 70, y + 3, 200, 12, PAN); v = v < 1e-4f ? 0 : 1 + 20 * log10f(v) / 54; gfx_fill(x + 70, y + 3, (int)(200 * (v < 0 ? 0 : v > 1 ? 1 : v)), 12, v > .97f ? HOT : c); }
static void shown(int i, char *o)
{
    float v = g(i); static const char *const keys[] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"}; static const char *const kinds[] = {"bowed strings", "reed", "glass"}, *const froms[] = {"what it hears", "MIDI", "a drone"}, *const gps[] = {"as heard", "octave down", "a fifth up", "octave up", "all of these"};
    switch (i) { case P_MODE: strcpy(o, modes[(int)v]); break; case P_FROM: strcpy(o, froms[(int)v]); break; case P_YWAVE: case P_YWAVE2: strcpy(o, py_waves[(int)v]); break; case P_YFILT: strcpy(o, py_filters[(int)v]); break; case P_YDIRT: strcpy(o, py_dirts[(int)v]); break; case P_HARMONY: strcpy(o, fx_harmonies[(int)v]); break; case P_ORDER: strcpy(o, fx_arps[(int)v]); break; case P_ARP: if (v <= 0) strcpy(o, "together"); else sprintf(o, "%.2f a second", v); break; case P_ENGINE: case P_ENGINE2: strcpy(o, engines[(int)v]); break; case P_SOUND: strcpy(o, sounds[(int)v].name); break; case P_RATIO: sprintf(o, "%.4g : 1", ratios[(int)v]); break; case P_WAVE: if (v >= 1) sprintf(o, "%.1f a second", v); else sprintf(o, "%.0f s long", 1 / v); break; case P_TPITCH: strcpy(o, gps[(int)v]); break; case P_RPITCH: case P_RFORM: case P_YSTEP2: sprintf(o, "%+d semitones", (int)v); break; case P_YOCT: sprintf(o, "%+d", (int)v); break; case P_YVOICES: sprintf(o, "%d", (int)v); break; case P_RSPEED: sprintf(o, "x %.1f", v); break;
    case P_CC1: case P_CC2: case P_CC3: case P_CC4: case P_CC5: case P_CC6: if (v < 0) strcpy(o, "off"); else sprintf(o, "CC %d", (int)v); break; case P_MODEL: strcpy(o, pw_name(v)); break; case P_KIND: strcpy(o, kinds[(int)v]); break; case P_DRONE: if ((int)g(P_MODE) == M_FX && v < 1) v = 13; if (v < 1) strcpy(o, "follows you"); else nname(440 * powf(2, (v + 23 - 69) / 12), o), *strchr(o, ' ') = 0; break; case P_MPE: strcpy(o, v < 1 ? is_dm(atomic_load(&from_dev)) ? "DM48X: a channel a note" : "when it says so" : v < 2 ? "yes" : v < 3 ? "no" : "a channel a note"); break; case P_OUT: strcpy(o, v < 1 ? "no" : v < 2 ? "as MPE" : v < 3 || (int)g(P_MODE) == M_HORN ? "on one channel" : "chords, one channel"); break; case P_PORT: snprintf(o, 40, "%.39s", to_name[0] ? to_name : "all but the player"); break; case P_HTAIL: if (px_tail(v) < .9995f) sprintf(o, "%.0f ms", px_tail(v) * 1000); else sprintf(o, "%.1f s", px_tail(v)); break;
    case P_EATT: case P_FUP: case P_FDECAY: case P_EREL: case P_FDOWN: { float t = i == P_EATT || i == P_FUP ? py_rise(v) : i == P_FDOWN ? fx_slow(v) : py_fall(v); if (t <= 0) strcpy(o, "at once"); else if (t < .9995f) sprintf(o, "%.0f ms", t * 1000); else sprintf(o, "%.1f s", t); break; }
    case P_YGLIDE: case P_HGLIDE: if (v <= 0) strcpy(o, "off"); else if (py_slide(v) < .9995f) sprintf(o, "%.0f ms", py_slide(v) * 1000); else sprintf(o, "%.1f s", py_slide(v)); break; case P_ONLYSLUR: case P_HONLY: strcpy(o, v > .5f ? "slurred notes only" : "all notes"); break; case P_PLAYER: strcpy(o, player[(int)v].name); break; case P_PHRASE: strcpy(o, v > .5f ? "partials, for any speed" : "the sound, for all engines"); break;
    case P_SAVED: if (v < 1 || v > nphr) sprintf(o, nphr ? "none (%d there)" : "none there yet", nphr); else snprintf(o, 36, "%.*s", (int)strlen(phr[(int)v - 1]) - 4, phr[(int)v - 1]); break;
    case P_KEEPS: case P_LEGATO: case P_SLUR: case P_CHORDS: case P_KEEP: case P_STEPS: case P_FEEDS: strcpy(o, v > .5f ? "yes" : "no"); break; case P_KEY: strcpy(o, keys[(int)v]); break; case P_NOTES: strcpy(o, ps_name(v)); break; case P_TUNE: snprintf(o, 40, "%s", pt_name(v)); break; case P_BEND: sprintf(o, "%d semitones", (int)v); break; default: sprintf(o, par[i].lo < 0 ? "%+d%%" : "%d%%", (int)lrintf(v * 100)); }
}
static int lev(int layer) { return runs(layer) && g(layer) > 0; }
static int in_use(int k)
{
    int fx_ = (int)g(P_MODE) == M_FX;
    if (k == P_PORT || k == P_STEPS || (k >= P_CC1 && k <= P_CC6)) return g(P_OUT) > .5f;
    if (k >= P_H1 && k <= P_HRUB) return g(P_MODEL) >= PW_MODELS; if (k == P_HGLIDE) return g(P_SLUR) > .5f; if (k == P_HONLY) return g(P_SLUR) > .5f && g(P_HGLIDE) > 0; if (!fx_) return 1;
    if (k == P_RESYN || k == P_VOC || k == P_SYNTH || k == P_TEX) return runs(k);
    if (k == P_CHORDS && mono() && !lev(P_RESYN) && !lev(P_VOC)) return 0; if (k == P_YVOICES && mono()) return 0;
    if (k == P_ONLYSLUR) return g(P_YGLIDE) > 0; if (k == P_LEGATO) return lev(P_SYNTH) || lev(P_VOC); if (k == P_YGLIDE) return lev(P_SYNTH) || lev(P_VOC) || lev(P_RESYN); if (k == P_PLAYER) return g(P_FROM) < 1; if (k == P_PHRASE) return lev(P_RESYN); if (k == P_DRONE) return (int)g(P_FROM) == FX_DRONE; if (k == P_CHORDS) return g(P_FROM) < 1 && !player[(int)g(P_PLAYER)].one; if (k == P_MPE || k == P_BEND) return (int)g(P_FROM) == FX_PLAYED;
    if (k == P_RSPEED) return lev(P_RESYN) && atomic_load(&phrase_is) == PR_PHRASE; if (k == P_RFORM) return lev(P_RESYN) || lev(P_VOC);
    if ((k >= P_RPITCH && k <= P_RPULL) || k == P_KEY || k == P_NOTES || k == P_TUNE) return lev(P_RESYN) || g(P_HARMONY) > 0; if (k == P_ORDER) return g(P_ARP) > 0; if (k == P_YCUT || k == P_YLOUD || k == P_YBRIGHT) return (int)g(P_YFILT) != PF_MOUTH && (lev(P_SYNTH)); if (k >= P_MORPH && k <= P_FEEDBACK) return ((int)g(P_YWAVE) == PY_WEST || ((int)g(P_YWAVE2) == PY_WEST && g(P_YMIX2) > 0)) && (lev(P_SYNTH) || lev(P_VOC)); if (k == P_FENV || k == P_FOPEN) return lev(P_SYNTH) && (int)g(P_YFILT) != PF_MOUTH; if (k == P_FDECAY || (k >= P_EATT && k <= P_EREL)) return lev(P_SYNTH) && (int)g(P_YFILT) != PF_MOUTH && (g(P_FENV) != 0 || atomic_load(&mv_by[P_FENV])); if (k >= P_FOLD && k <= P_GATED) return lev(P_SYNTH); if (k == P_YSHAPE && (int)g(P_YWAVE) == PY_WEST && g(P_YMIX2) <= 0) return 0; if (k == P_YWAVE2 || k == P_YSTEP2 || k == P_YMIX2 || k == P_KEEP) return lev(P_SYNTH) || lev(P_VOC); if (k == P_YFILT || k == P_YDIRT || k == P_YDRIVE) return lev(P_SYNTH); if (k >= P_YWAVE && k <= P_YVOICES) return lev(P_SYNTH) || lev(P_VOC); if (k >= P_TSIZE && k <= P_TPITCH) return lev(P_TEX);
    return 1;
}
/* a closer look at one setting: finer steps, what it does, and what moves it */
static int pop, pop_at;       /* open; its line: the value, moved by, how far */
/* what a setting is called: the electronic instruments have names of their own for two */
static const char *title(int k)
{
    int m = (int)g(P_MODEL) - PW_MODELS; const char *n = par[k].name; if (m >= 0 && k >= P_H1 && k <= P_H4) return px_kind[m].set[k - P_H1].name;
    if (m >= 0 && k == P_GROWL && (int)g(P_MODE) == M_HORN) return "Dirt"; return strncmp(n, "Mic: ", 5) ? n : n + 5;
}
static const char *about(int k)
{
    static const char *const kind[PW_MODELS] = {"Reed and cylinder.", "Reed and cone.", "A jet of air.", "A free reed, as in a harmonica."}; int hm = (int)g(P_MODEL), hx = hm - PW_MODELS;
    if (k == P_MODEL) return hx < 0 ? kind[hm] : px_kind[hx].what; if (hx >= 0 && k >= P_H1 && k <= P_H4) return px_kind[hx].set[k - P_H1].what;
    if (k == P_HTAIL) return "How long a note rings on: 20 ms to 8 s."; if (k == P_HRUB) return "A warm growl between notes blown together. One alone never changes.";
    switch (k) {
    case P_OWN: return "Your sound as it comes in, not delayed. 0 if you blend it in the mixer."; case P_RESYN: return "Your sound built again from its partials and breath."; case P_SYNTH: return "Oscillators and a filter, played by your notes and loudness."; case P_VOC: return "Your spectrum on the synth's oscillators."; case P_TEX: return "A cloud made of what you have just played.";
    case P_FROM: return "Who plays the resynthesis, synth and vocoder. Your sound shapes them."; case P_CHORDS: return "Up to four notes at once. Off: one, whatever sounds."; case P_DRONE: return "The note it stays on, for sounds with no pitch of their own.";
    case P_RPITCH: return "Moves the notes. The formants stay where they are."; case P_RFORM: return "Moves the formants, and the vocoder's: a larger or smaller body."; case P_RHARM: return "New harmonics over each note, up to the 16th."; case P_RSUB: return "An octave under each note, hollow."; case P_RSPREAD: return "Partials further apart, or closer: bells, metal, glass."; case P_RBLUR: return "Each partial takes its time: from a smear to a held cloud.";
    case P_RDETAIL: return "How many partials: 3 at 0, 48 at 100%. Fewer is lighter work."; case P_RBREATH: return "The noise between the partials. 50% is as played."; case P_RPULL: return "Every partial goes to the nearest note of Key and Notes in the key."; case P_RSPEED: return "For a phrase (X): 0 stands still, below 0 is backwards.";
    case P_YWAVE: return "\"The sound itself\" goes straight into the filter: the quickest of all."; case P_YSHAPE: return "Folding, detune, pulse width or FM depth, as the waveform has it."; case P_YCUT: return "Where the filter starts. It follows the notes by half."; case P_YRES: return "How much the filter sings."; case P_YLOUD: return "Play harder and the filter opens."; case P_YBRIGHT: return "A brighter sound opens the filter.";
    case P_YATT: return "3 ms to 1 s."; case P_YREL: return "How long a note rings on: 10 ms to 5 s."; case P_YGLIDE: return "How long the pitch takes to the next note. It smooths small steps too."; case P_YVOICES: return "How many can ring at once. Fewer is lighter work."; case P_TSIZE: return "30 ms to half a second."; case P_TREACH: return "How far back the grains are taken from: now, to 5 seconds ago."; case P_GATE: return "Quieter than this is taken as silence.";
    case P_ENGINE: return "What is made of your sound. Its level is below."; case P_ENGINE2: return "One more beside it. None leaves more of the Brick free."; case P_SOUND: return "A starting point. It sets the layers, the synth and what it needs."; case P_MORPH: return "West coast: sine, triangle, square, saw, and your sound's own wave."; case P_FM: return "West coast: a sine bends the waveform. Softly at first."; case P_RATIO: return "The bending sine's pitch to the note's. Whole numbers ring true."; case P_FEEDBACK: return "The bending sine bends itself too: brighter, then rough.";
    case P_FOLD: return "Folds any waveform over on itself, up to two times and more."; case P_SYM: return "Folds one side sooner: even harmonics."; case P_GATED: return "A quieter note is a duller one too, as through a vactrol."; case P_FENV: return "Each note moves the filter up and back. Below 0: down and back."; case P_EATT: return "How long it takes to open: at once, to 2 s."; case P_FDECAY: return "How long it takes to fall to the sustain: 10 ms to 3 s."; case P_ESUS: return "Where it stays while the note lasts."; case P_EREL: return "How long it takes to close after the note: 10 ms to 3 s."; case P_LEGATO: return "Yes: a slurred note only changes the pitch. Tongue it to start afresh."; case P_ONLYSLUR: case P_HONLY: return "Slurred: a tongued note starts on its own pitch, at once.";
    case P_PLAYER: return "It listens only for notes this can play. Fewer wrong octaves."; case P_KEEPS: return "X keeps the sound and the settings in the app's phrases folder."; case P_SAVED: return "It goes round in place of the mic. X here: back to live, and again."; case P_PHRASE: return "Partials: only resynthesis, but Phrase speed can slow or reverse it."; case P_HGLIDE: return "How long the pitch takes from one note to the next, for one note, slurred.";
    case P_FOPEN: return "Your loudness, at the speed set below, opens the filter, or closes it."; case P_FSENS: return "Higher for a quiet sound. The bar at the top right should move freely."; case P_FUP: return "The longest it takes to rise: at once, to 2 s."; case P_FDOWN: return "The longest it takes to fall: at once, to 5 s.";
    case P_YWAVE2: return "A second oscillator beside the first."; case P_YSTEP2: return "How far from the first: 7 is a fifth, 12 an octave, .1 a slow beat."; case P_YMIX2: return "0 only the first, 50% both, 100% only the second."; case P_YFILT: return "\"Your mouth\": your two formants shape it, as if it were sung.";
    case P_YDIRT: return "Warm rounds off, fold adds harmonics, crush makes it coarse."; case P_YDRIVE: return "Before the filter, for each voice alone: chords stay clear."; case P_KEEP: return "Yes: the waveform made from the sound stays as it is now. Play on with it.";
    case P_HARMONY: return "Notes added in the key, for the synth and vocoder."; case P_ARP: return "The notes of a chord or harmony in turn. 0: together."; case P_ORDER: return "The order they come in."; case P_WAVE: return "The speed of \"a slow wave\", which can move other settings.";
    case P_BEND: return "Semitones for a full bend, for a controller that doesn't say."; case P_SLUR: return "For a wind controller on one channel. Off: chords."; default: return k >= P_CC1 && k <= P_CC6 ? "The controller number it is sent as. Below 0: off." : ""; }
}
static float fine(int k) { return par[k].step < 1 ? par[k].hi - par[k].lo > 2.5f ? .01f : .002f : k == P_RPITCH || k == P_RFORM || k == P_YSTEP2 ? .05f : par[k].step; }
static void draw_pop(int k, const char *nm)
{
    char a[40], t[96]; const int x = 28, y = 186, w = 584; gfx_fill(x - 3, y - 3, w + 6, 226, ACC); gfx_fill(x, y, w, 220, BG); gfx_text(x + 16, y + 10, nm, ACC, FONT_LARGE);
    float v = g(k); shown(k, a); if (par[k].step < 1 && k != P_RSPEED && k != P_ARP && k != P_WAVE) sprintf(a, "%.1f%%", v * 100); if (k == P_RPITCH || k == P_RFORM || k == P_YSTEP2) sprintf(a, "%+.2f semitones", v); if (k == P_RSPEED) sprintf(a, "x %.2f", v);
    int by = atomic_load(&mv_by[k]), n = movable(k) ? 3 : 1; float far_ = atomic_load(&mv_far[k]); const char *const names[3] = {"Value", "Moved by", "How far"};
    for (int i = 0; i < n; i++) { int q = y + 48 + 32 * i; gfx_fill(x + 8, q, w - 16, 28, i == pop_at ? 0x2c4047 : PAN); if (i == pop_at) gfx_fill(x + 8, q, 4, 28, ACC); txt(x + 22, q + 5, names[i], i == 2 && !by ? 0x506065 : INK); if (i == 2) sprintf(t, "%+d%%", (int)lrintf(far_ * 100)); txt(x + 130, q + 5, i == 0 ? a : i == 1 ? movers[by] : t, i == 2 && !by ? 0x506065 : ACC); }
    float lo = par[k].lo, span = par[k].hi - lo, u = (v - lo) / span; int bx = x + 340, bw = 220, by_ = y + 48 + 10; gfx_fill(bx, by_, bw, 8, 0x12181b); gfx_fill(bx, by_, (int)(bw * u), 8, ACC);
    if (n > 1 && by) { float e = u + far_; e = e < 0 ? 0 : e > 1 ? 1 : e; int a0 = (int)(bw * (e < u ? e : u)), a1 = (int)(bw * (e < u ? u : e)); gfx_fill(bx + a0, by_ + 10, a1 - a0, 4, HOT); }       /* where it can be moved to */
    txt(x + 16, y + 156, about(k), INK); txt(x + 16, y + 190, "UP/DOWN line  L2/R2 faster  A/B next setting  SELECT close", DIM);
}
/* the top moves with the sound: drawn 25 times a second. The pages: only when something on them has changed */
static void draw_top(int mode, int y0)
{
    gfx_fill(0, 0, W, y0, BG); touched(0, y0); char t[96], a[40]; gfx_text(16, 8, "PNEUMA", ACC, FONT_LARGE);
    static const char *const areas[] = {"WIND CONTROLLER", "MIC"}; for (int i = 0; i < 2; i++) { int x = i ? 368 : 190, on = (mode > 0) == i; txt(x, 14, areas[i], on ? INK : 0x506065); if (!on) txt(x + (i ? 36 : 144), 14, "L1", DIM); if (on) gfx_fill(x, 33, i ? 28 : 140, 3, ACC); }
    int ph = atomic_load(&phrase_is), tp = atomic_load(&tape.state); if (!ph && tp && mode) { snprintf(t, sizeof t, tp == TP_RECORD ? "RECORDING %.1f s" : "PHRASE %.1f s", atomic_load(&tape.len) / 48000.f); txt(440, 14, t, tp == TP_RECORD ? HOT : ACC); } else if (atomic_load(&frozen)) txt(440, 14, "FROZEN", HOT); else if (mode == M_FX && ph) { snprintf(t, sizeof t, ph == PR_RECORD ? "RECORDING %.1f s" : "PHRASE %.1f s", atomic_load(&phrase_s)); txt(440, 14, t, ph == PR_RECORD ? HOT : ACC); }
    if (usb_gone) { gfx_fill(12, 40, W - 24, 24, HOT); snprintf(t, sizeof t, "%.28s has left USB. Check its cable and its power.", usb_name); txt(20, 43, t, BG); } else {
    meter(16, 44, "In", atomic_load(&m_in), ACC); if (mode == M_FX && !strcmp(here()->name, "ENV")) txt(330, 44, "Follower", DIM), gfx_fill(414, 47, 186, 12, PAN), gfx_fill(414, 47, (int)(186 * atomic_load(&fx.follow)), 12, HOT); else meter(330, 44, "Out", atomic_load(&m_out), ACC); }
    { float x = atomic_load(&m_load); snprintf(t, sizeof t, "%d%%", (int)(x * 100)); txt(596, 14, t, x > .7f ? HOT : 0x506065); }        /* how much of its time the sound takes, at worst lately */
    if (mode) { static const char *const vn[PM_CCS] = {"loud", "breath", "bright", "throat", "jaw", "tongue"}; const int top = 68, h = 80;
        gfx_fill(16, top, 392, h, PAN); for (int i = 0; i < 64; i++) { int b = (int)(atomic_load(&h_band[i]) * (h - 18)); gfx_fill(20 + 6 * i, top + h - b, 5, b, 0x3d6d68); }
        for (int i = 0; i < 2; i++) { float x = log2f(atomic_load(&h_form[i]) / 80) / 6.6439f; if (x > 0 && x < 1 && atomic_load(&h_val[0]) > 0) gfx_fill(20 + (int)(384 * x), top + 18, 2, h - 18, HOT); }
        int x = 22; for (int i = 0; i < PN_VOICES; i++) { float hz = atomic_load(&h_hz[i]); if (hz > 0) { nname(hz, a); txt(x, top + 2, a, INK); x += 94; } } if (x == 22) txt(22, top + 2, "Listening", DIM);
        for (int i = 0; i < PM_CCS; i++) { int cx = i < 3 ? 420 : 526, cy = top + 27 * (i % 3); txt(cx, cy, vn[i], DIM); gfx_fill(cx, cy + 20, 98, 4, PAN); gfx_fill(cx, cy + 20, (int)(98 * atomic_load(&h_val[i])), 4, i > 3 ? HOT : ACC); }}
    else { snprintf(t, sizeof t, midi_count() ? "Playing from: %.40s" : "Plug a wind controller or keyboard into the top port", midi_name()); txt(16, 72, t, SDL_GetTicks() - atomic_load(&m_on) < 200 ? INK : DIM); }
}
static void draw_pages(int mode, int y0, const char *foot)
{
    gfx_fill(0, y0, W, H - y0, BG); touched(y0, H); char t[96], a[40];
    for (int i = 0, x = 16; i < 9 && pages[mode][i].name; i++) { if (!has(mode, i)) continue; int w = (int)strlen(pages[mode][i].name) * 9 + 14; if (i == page[mode]) gfx_fill(x, y0, w, 24, 0x2c4047); txt(x + 7, y0 + 3, pages[mode][i].name, i == page[mode] ? ACC : DIM); x += w + 3; }
    const Page *p = here(); int n = rows(p), c = curs[mode][page[mode]], fit = (H - 36 - (y0 + 28)) / 30, top = c - fit / 2; if (top > n - fit) top = n - fit; if (top < 0) top = 0;
    for (int i = 0; i < fit && top + i < n; i++) { int k = p->row[top + i], y = y0 + 34 + i * 30, on = top + i == c, used = in_use(k); const char *nm = title(k); if (k == P_MODE) nm = "What it does"; if (mode == M_FX && k == P_DRONE) nm = "Drone";
        gfx_fill(12, y - 4, W - 24, 27, on ? 0x2c4047 : PAN); if (on) gfx_fill(12, y - 4, 4, 27, ACC); snprintf(t, sizeof t, "%c%s", nm[0] >= 'a' && nm[0] <= 'z' ? nm[0] - 32 : nm[0], nm + 1); txt(28, y, t, used ? INK : 0x506065); shown(k, a); txt(330, y, a, used ? ACC : 0x506065); if (mode == M_FX && atomic_load(&mv_by[k])) gfx_disc(318, y + 9, 4, HOT);
        if (par[k].step < 1) gfx_fill(480, y + 6, (int)(140 * (g(k) - par[k].lo) / (par[k].hi - par[k].lo)), 6, used ? ACC : 0x506065); }
    if (n > fit) gfx_fill(W - 8, y0 + 30 + 30 * fit * top / n, 4, 30 * fit * fit / n, 0x506065);
    gfx_fill(0, H - 34, W, 34, PAN); txt(16, H - 26, foot, DIM);
    if (pop) { int k = p->row[c]; const char *nm = title(k); draw_pop(k, k == P_MODE ? "What it does" : nm); }
    upd_draw(INK, DIM, ACC, BG);
}
static uint32_t mix(uint32_t h, const void *p, int n) { const uint8_t *b = p; while (n--) h = (h ^ *b++) * 16777619u; return h; }
/* brickio's audio pop-up, over the page */
static void uap_f(int x, int y, int w, int h, unsigned c, void *u) { (void)u; gfx_fill(x, y, w, h, c); }
static void uap_t(int x, int y, const char *s, unsigned c, void *u) { (void)u; txt(x, y, s, c); }
static UapDraw *looks(void) { static UapDraw d = {.fill = uap_f, .text = uap_t, .lh = 26, .box = BG, .frame = ACC, .title = ACC, .fg = INK, .dim = DIM, .sel = 0x2c4047, .accent = ACC, .warn = HOT}; d.cw = gfx_text_w("M", FONT_SMALL); return &d; }
static void draw_audio(void) { uap_draw(looks(), 0, 0, W, H); }
static int pre_open, pre_naming; static void draw_presets(void);
static int uap_new;              /* a button has changed it */
static void draw(void)
{
    static int open, age; if (uap_is_open() || pre_open || open) { if (open == (uap_is_open() | pre_open << 1) && !uap_new && !all && ++age < 10) return; age = uap_new = 0; open = uap_is_open() | pre_open << 1; all = 1; }      /* its figures five times a second */
    static uint32_t was; static int turn, last = -1; int mode = g(P_MODE), y0 = mode ? 156 : 98; const char *foot = note[0] && SDL_GetTicks() - note_t < 4000 ? note : mode == M_FX ? "A/B page  SELECT edit, hold: presets  X phrase  " UAP_HINT : mode == M_MIC ? "A/B page  SELECT edit, hold: presets  X phrase  " UAP_HINT : "A/B page  SELECT edit, hold: presets  Y usual  " UAP_HINT;
    uint32_t h = 2166136261u; for (int i = 0; i < P_N; i++) { float v = g(i); h = mix(h, &v, 4); } for (int i = 0; i < P_N; i++) { int by = atomic_load(&mv_by[i]); float v = atomic_load(&mv_far[i]); h = mix(h, &by, 4); h = mix(h, &v, 4); } int st[] = {pop, pop_at, page[mode], curs[mode][page[mode]], atomic_load(&phrase_is), is_dm(atomic_load(&from_dev)), upd_box()}; h = mix(h, st, sizeof st); h = mix(h, foot, strlen(foot)); h = mix(h, to_name, strlen(to_name));
    if (all || h != was || mode != last) draw_pages(mode, y0, foot), was = h, turn = 0;
    if (all || !(turn++ & 1) || mode != last) draw_top(mode, y0);
    if (pre_open) draw_presets(); if (uap_is_open()) draw_audio();
    last = mode;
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
static void a_sound(int n)            /* everything of the synthesis to its usual place, then what this sound has of its own */
{
    for (int k = P_OWN; k < P_PLAYER; k++) if (k != P_SOUND && k != P_FROM && k != P_CHORDS && !(k >= P_CC1 && k <= P_CC6)) atomic_store(&val[k], par[k].def), atomic_store(&mv_by[k], 0);
    for (int k = 0; k < 16 && sounds[n].set[k].p; k++) atomic_store(&val[sounds[n].set[k].p], sounds[n].set[k].v);
    int solo = n == 5 || n == 16;      /* acid wire, crushed bass */
    { const int e[4] = {solo ? E_MONO : E_POLY, E_VOC, E_RESYN, E_GRAINS}; int c = 0; atomic_store(&val[P_ENGINE2], E_NONE); for (int k = 0; k < 4 && c < 2; k++) if (g(layer_of(e[k])) > 0) atomic_store(&val[c++ ? P_ENGINE2 : P_ENGINE], e[k]); }
    if (n == 1) atomic_store(&mv_by[P_FOLD], MV_LOUD), atomic_store(&mv_far[P_FOLD], .5f);
    if (n == 3) atomic_store(&mv_by[P_FEEDBACK], MV_ROUGH), atomic_store(&mv_far[P_FEEDBACK], .8f);
    if (n == 11) atomic_store(&mv_by[P_YCUT], MV_WAVE), atomic_store(&mv_far[P_YCUT], .3f);
}
/* each electronic instrument keeps its own settings as they were left */
static float own[PX_KINDS][5]; static int own_of = -1;
static void own_first(void) { for (int m = 0; m < PX_KINDS; m++) { for (int i = 0; i < 4; i++) own[m][i] = px_kind[m].set[i].at; own[m][4] = px_kind[m].tail; } }
static void own_keep(void) { if (own_of >= 0) for (int i = 0; i < 5; i++) own[own_of][i] = g(P_H1 + i); }
static void own_take(void) { int m = (int)g(P_MODEL) - PW_MODELS; if (m == own_of) return; own_keep(); own_of = m; if (m >= 0) for (int i = 0; i < 5; i++) atomic_store(&val[P_H1 + i], own[m][i]); }
static int phr_want = -1;        /* the one to play, once the audio has let go of the last */
static void set(int i, float v) { if (i == P_SOUND && v >= 1 && v <= par[i].hi) a_sound(v); if ((i == P_ENGINE || i == P_ENGINE2) && v >= 1 && v <= par[i].hi) { int l = layer_of(v); if (g(l) < .05f) atomic_store(&val[l], .7f); } v = v < par[i].lo ? par[i].lo : v > par[i].hi ? par[i].hi : v; if (i == P_SAVED) { if (v > nphr) v = nphr; atomic_store(&val[i], v); phr_want = v; return; } if (i == P_TUNE && v >= pt_count()) v = pt_count() - 1; if (i == P_MODE && (int)g(P_MODE) != M_HORN && v < 1) v = 1; if (i == P_OUT && (int)g(P_MODE) == M_HORN && v > S_ONE) v = S_ONE;
    if (i >= P_CC1 && i <= P_CC6) while (v == 6 || v == 38 || (v >= 96 && v <= 101)) v += v > g(i) ? 1 : -1;        /* set-up, not controls */
    atomic_store(&val[i], v); if (i == P_MODEL) own_take(); dirty = 1; dirty_t = SDL_GetTicks(); }
static int settings_to(const char *tmp, const char *path) { FILE *f = fopen(tmp, "w"); if (!f) return 0; for (int i = 0; i < P_N; i++) if (i != P_PORT && i != P_TUNE && i != P_SAVED && !(i >= P_H1 && i <= P_HTAIL)) fprintf(f, "%s=%g\n", par[i].name, g(i)); for (int i = 0; i < P_N; i++) if (atomic_load(&mv_by[i])) fprintf(f, "%s moved by=%d %g\n", par[i].name, atomic_load(&mv_by[i]), atomic_load(&mv_far[i])); own_keep(); for (int m = 0; m < PX_KINDS; m++) fprintf(f, "%s=%g %g %g %g %g\n", px_kind[m].name, own[m][0], own[m][1], own[m][2], own[m][3], own[m][4]); fprintf(f, "Port=%s\nTuning=%s\n", to_name, pt_name(g(P_TUNE))); int ok = !fflush(f) && !fsync(fileno(f)); ok &= !fclose(f); return ok && !rename(tmp, path); }
static void save(void) { settings_to("pneuma.new", "pneuma.txt"); dirty = 0; }
/* a phrase just recorded: to the card on a thread of its own, from a copy, so that nothing waits for it */
typedef struct { int n; char name[64]; float x[]; } Kept;
static void *phr_write(void *u) { Kept *k = u; nice(10); struct sched_param sp = {0}; pthread_setschedparam(pthread_self(), SCHED_OTHER, &sp); char p[90]; snprintf(p, sizeof p, "phrases/%s.wav", k->name); int ok = wav_write(p, k->x, k->n); snprintf(phr_name, sizeof phr_name, "%s", k->name); atomic_store(&phr_done, ok ? 1 : -1); free(k); return NULL; }
static void phr_keep(void)
{
    static char used[80], t[80]; int n = atomic_load(&tape.len), no = 1; if (atomic_exchange(&phr_busy, 1)) return;
    mkdir("phrases", 0755); for (; no <= SAVED; no++) { snprintf(used, sizeof used, "phrases/phrase %03d.wav", no); if (access(used, F_OK)) { snprintf(used, sizeof used, "phrases/phrase %03d.txt", no); if (access(used, F_OK)) break; } }
    Kept *k = no <= SAVED ? malloc(sizeof *k + n * sizeof(float)) : NULL; pthread_t th; if (!k) { atomic_store(&phr_done, -1); return; }
    k->n = n; snprintf(k->name, sizeof k->name, "phrase %03d", no); memcpy(k->x, tape.buf, n * sizeof(float)); snprintf(t, sizeof t, "phrases/phrase %03d.new", no); settings_to(t, used);
    if (pthread_create(&th, NULL, phr_write, k)) free(k), atomic_store(&phr_done, -1); else pthread_detach(th);
}
static void phrases(void)              /* once a frame */
{
    static int was, mine, which; static float *x; static int n; int st = atomic_load(&tape.state);
    if (was == TP_RECORD && st == TP_PLAY && !mine && g(P_KEEPS) > .5f) phr_keep();
    was = st; int d = atomic_exchange(&phr_done, 0); if (d) { char t[96]; phr_scan(); atomic_store(&phr_busy, 0); if (d > 0) snprintf(t, sizeof t, "Playing it round. Kept as %.40s", phr_name); else strcpy(t, "Playing it round. Couldn't keep it on the card"); say(t); }
    if (phr_want == 0) { tp_stop(&tape); phr_want = -1; }
    else if (phr_want > 0 && phr_want <= nphr) { char p[90], t[96]; if (x && which != phr_want) free(x), x = NULL; if (!x) { which = phr_want; snprintf(p, sizeof p, "phrases/%s", phr[phr_want - 1]); x = wav_read(p, TP_LEN, &n); if (!x || n < 1000) { free(x); x = NULL; phr_want = -1; tp_stop(&tape); say("That file isn't a sound it can read"); return; } }
        mine = 1; if (tp_load(&tape, x, n)) { free(x); x = NULL; phr_want = -1; snprintf(t, sizeof t, "Playing %.60s round", phr[(int)g(P_SAVED) - 1]); say(t); } }
    if (st == TP_LIVE) mine = 0;
}
/* what belongs to a sound, in each area; the rest (ports, gates, MIDI, the phrase) is how things are set up, and no preset touches it */
static int of_area(int i, int m)
{
    if (i == P_KEY || i == P_NOTES || i == P_TUNE) return m != M_MIC;
    if (m == M_HORN) return (i >= P_MODEL && i <= P_SPACE) || i == P_SLUR || i == P_LEVEL || (i >= P_HGLIDE && i <= P_HONLY) || (i >= P_H1 && i <= P_HRUB);
    if (m == M_MIC) return i >= P_BODY && i <= P_HALL; return i == P_DRONE || (i >= P_OWN && i < P_PLAYER && !(i >= P_CC1 && i <= P_CC6) && i != P_FSENS);
}
static void take_line(char *l, int area)        /* area -1: everything */
{
    char *e = strchr(l, '='); if (!e) return; { static const char *const old[3][2] = {{"Glide", "Portamento"}, {"Filter at each note", "Envelope opens filter"}, {"and its fall", "Envelope decay"}}; for (int k = 0; k < 3; k++) { size_t q = strlen(old[k][0]); if (!strncmp(l, old[k][0], q)) { char t[100]; snprintf(t, sizeof t, "%s%.60s", old[k][1], l + q); strcpy(l, t); e = strchr(l, '='); break; } } } *e = 0; { int m = 0; float x[5]; for (; m < PX_KINDS; m++) if (!strcmp(l, px_kind[m].name)) break; if (m < PX_KINDS) { if (area >= 0) return; if (sscanf(e + 1, "%f %f %f %f %f", x, x + 1, x + 2, x + 3, x + 4) == 5) for (int i = 0; i < 5; i++) if (x[i] >= 0 && x[i] <= 1) own[m][i] = x[i]; return; } }
        if (!strcmp(l, "Port")) { if (area >= 0) return; snprintf(to_name, sizeof to_name, "%.*s", (int)strcspn(e + 1, "\r\n"), e + 1); return; } if (!strcmp(l, "Tuning")) { if (area >= 0 && !of_area(P_TUNE, area)) return; e[1 + strcspn(e + 1, "\r\n")] = 0; atomic_store(&val[P_TUNE], pt_find(e + 1)); return; }        /* by name: the file may have changed */
        { char *q = strstr(l, " moved by"); int by; float x; if (q && !q[9]) { *q = 0; for (int i = 0; i < P_N; i++) if ((area < 0 || of_area(i, area)) && movable(i) && !strcmp(l, par[i].name) && sscanf(e + 1, "%d %f", &by, &x) == 2 && by > 0 && by < MV_N && x >= -1 && x <= 1) atomic_store(&mv_by[i], by), atomic_store(&mv_far[i], x); return; } }
        for (int i = 0; i < P_N; i++) if ((area < 0 || of_area(i, area)) && !strcmp(l, par[i].name)) { float v = strtof(e + 1, NULL); if (v >= par[i].lo && v <= par[i].hi) atomic_store(&val[i], v); } }
static void load(void) { for (int i = 0; i < P_N; i++) atomic_store(&val[i], par[i].def); pt_load("tunings.txt"); own_first(); FILE *f = fopen("pneuma.txt", "r"); char l[100]; if (!f) return; while (fgets(l, 100, f)) take_line(l, -1); fclose(f); }
/* presets: a folder for each area, a file for each sound. SELECT, held, opens the list */
static const char *const pre_dir[3] = {"presets/wind", "presets/taken apart", "presets/synthesis"}; enum { PRE_MAX = 500, PRE_TOP = 2 };
static char (*pre)[40]; static int npre, pre_open, pre_at[3], pre_sure, pre_naming, pre_new; static char pre_now[3][40]; static float pre_was[P_N], pre_wf[P_N]; static int pre_wb[P_N];
static void pre_scan(void)
{
    if (!pre) pre = malloc(PRE_MAX * sizeof *pre); npre = 0; DIR *d = pre ? opendir(pre_dir[(int)g(P_MODE)]) : NULL; if (!d) return;
    for (struct dirent *e; (e = readdir(d)) && npre < PRE_MAX;) { int l = strlen(e->d_name); if (l > 4 && l < 44 && e->d_name[0] != '.' && !strcasecmp(e->d_name + l - 4, ".txt")) snprintf(pre[npre++], sizeof *pre, "%.*s", l - 4, e->d_name); } closedir(d); qsort(pre, npre, sizeof *pre, by_name);
}
static void pre_show(void) { int m = g(P_MODE); mkdir("presets", 0755); mkdir(pre_dir[m], 0755); pre_scan(); pre_open = 1; pre_sure = 0; pop = 0; for (int i = 0; i < P_N; i++) pre_was[i] = g(i), pre_wb[i] = atomic_load(&mv_by[i]), pre_wf[i] = atomic_load(&mv_far[i]); if (pre_at[m] >= npre + PRE_TOP) pre_at[m] = 0; }
static void pre_path(char *p, int n, const char *name) { snprintf(p, n, "%s/%s.txt", pre_dir[(int)g(P_MODE)], name); }
static int pre_write(const char *name)
{
    char p[100], t[110]; int m = g(P_MODE); pre_path(p, sizeof p, name); snprintf(t, sizeof t, "%s.new", p); FILE *f = fopen(t, "w"); if (!f) return 0;
    for (int i = 0; i < P_N; i++) if (of_area(i, m)) { if (i == P_TUNE) fprintf(f, "Tuning=%s\n", pt_name(g(i))); else fprintf(f, "%s=%g\n", par[i].name, g(i)); if (atomic_load(&mv_by[i])) fprintf(f, "%s moved by=%d %g\n", par[i].name, atomic_load(&mv_by[i]), atomic_load(&mv_far[i])); }
    int ok = !fflush(f) && !fsync(fileno(f)); ok &= !fclose(f); if (!ok || rename(t, p)) { unlink(t); return 0; } snprintf(pre_now[m], sizeof *pre_now, "%.39s", name); return 1;
}
static void pre_changed(void) { if ((int)g(P_MODE) == M_HORN) { own_keep(); own_of = (int)g(P_MODEL) - PW_MODELS; own_keep(); } dirty = 1; dirty_t = SDL_GetTicks(); }
static int pre_read(const char *name)
{
    char p[100], l[100]; int m = g(P_MODE); pre_path(p, sizeof p, name); FILE *f = fopen(p, "r"); if (!f) return 0; if (m == M_HORN) own_keep(), own_of = -1;
    for (int i = 0; i < P_N; i++) if (of_area(i, m)) atomic_store(&val[i], par[i].def), atomic_store(&mv_by[i], 0); while (fgets(l, sizeof l, f)) take_line(l, m); fclose(f); pre_changed(); snprintf(pre_now[m], sizeof *pre_now, "%.39s", name); return 1;
}
static void pre_back(void) { int m = g(P_MODE); if (m == M_HORN) own_keep(), own_of = -1; for (int i = 0; i < P_N; i++) if (of_area(i, m)) atomic_store(&val[i], pre_was[i]), atomic_store(&mv_by[i], pre_wb[i]), atomic_store(&mv_far[i], pre_wf[i]); pre_changed(); }
static void pre_name(int new_)         /* the keyboard, with a name to start from that nobody has yet */
{
    int m = g(P_MODE); char a[40], b[40]; pre_new = new_; pre_naming = 1; if (!new_) snprintf(b, sizeof b, "%s", pre[pre_at[m] - PRE_TOP]); else { const char *w = m == M_HORN ? pw_name(g(P_MODEL)) : m == M_MIC ? "TAKEN APART" : g(P_SOUND) > 0 ? sounds[(int)g(P_SOUND)].name : engines[(int)g(P_ENGINE)]; np_fit(a, sizeof a, w, 20); for (int n = 1; n < 1000; n++) { char p[100]; snprintf(b, sizeof b, "%s-%d", a, n); pre_path(p, sizeof p, b); if (access(p, F_OK)) break; } }
    NpOpen o = {.title = new_ ? "SAVE PRESET" : "RENAME PRESET", .name = b}; np_open(&o);
}
static void pre_named(int k)
{
    static const int8_t to[BI_COUNT] = {[BI_UP] = NP_UP + 1, [BI_DOWN] = NP_DOWN + 1, [BI_LEFT] = NP_LEFT + 1, [BI_RIGHT] = NP_RIGHT + 1, [BI_A] = NP_A + 1, [BI_B] = NP_B + 1, [BI_X] = NP_X + 1, [BI_Y] = NP_Y + 1, [BI_L1] = NP_L1 + 1, [BI_R1] = NP_R1 + 1, [BI_START] = NP_START + 1, [BI_SELECT] = NP_SELECT + 1};
    int m = g(P_MODE), q = to[k] ? np_button(to[k] - 1) : NP_OPEN; char n[40], p[100], o[100], t[96]; if (q == NP_OPEN) return; pre_naming = 0; if (q != NP_SAVED) return; np_result(n, sizeof n, NULL, NULL, 0); if (!n[0]) { say("It needs a name"); return; } pre_path(p, sizeof p, n);
    if (!access(p, F_OK)) { if (!pre_new && !strcmp(n, pre[pre_at[m] - PRE_TOP])) return; say("That name is taken"); return; }
    if (pre_new) { snprintf(t, sizeof t, pre_write(n) ? "Saved as %s" : "Couldn't save %s", n); say(t); } else { pre_path(o, sizeof o, pre[pre_at[m] - PRE_TOP]); if (rename(o, p)) say("Couldn't rename it"); else { if (!strcmp(pre_now[m], pre[pre_at[m] - PRE_TOP])) snprintf(pre_now[m], sizeof *pre_now, "%s", n); say("Renamed"); } }
    pre_scan(); for (int i = 0; i < npre; i++) if (!strcmp(pre[i], n)) pre_at[m] = i + PRE_TOP;
}
static void pre_press(int k)
{
    if (pre_naming) { pre_named(k); return; } int m = g(P_MODE), *at = &pre_at[m], n = npre + PRE_TOP, on = *at >= PRE_TOP; char p[100], t[96]; const char *nm = on ? pre[*at - PRE_TOP] : ""; int sure = pre_sure; pre_sure = 0;
    if (k == BI_B || k == BI_SELECT) { pre_open = 0; return; }
    if (k == BI_UP) *at = (*at + n - 1) % n; if (k == BI_DOWN) *at = (*at + 1) % n; if (k == BI_L2) *at = *at > 8 ? *at - 8 : 0; if (k == BI_R2) *at = *at + 8 < n ? *at + 8 : n - 1;
    if (k == BI_A) { if (!*at) pre_name(1); else if (*at == 1) pre_back(), say("As it was when you opened this list"); else { snprintf(t, sizeof t, pre_read(nm) ? "%s" : "Couldn't read %s", nm); say(t); } }
    if (!on) return;
    if (k == BI_Y) pre_name(0);
    if (k == BI_X) { if (sure != BI_X + 1) pre_sure = BI_X + 1; else { snprintf(t, sizeof t, pre_write(nm) ? "Saved over %s" : "Couldn't save %s", nm); say(t); } }
    if (k == BI_L1) { if (sure != BI_L1 + 1) pre_sure = BI_L1 + 1; else { pre_path(p, sizeof p, nm); say(unlink(p) ? "Couldn't delete it" : "Deleted"); pre_scan(); if (*at >= npre + PRE_TOP) *at = npre + PRE_TOP - 1; } }
}
static float usual(int k) { int m = (int)g(P_MODEL) - PW_MODELS; return k == P_MODE ? M_FX : m >= 0 && k >= P_H1 && k <= P_H4 ? px_kind[m].set[k - P_H1].at : m >= 0 && k == P_HTAIL ? px_kind[m].tail : par[k].def; }
static void press(int k)
{
    int big = k == BI_L2 || k == BI_R2, d = k == BI_LEFT || k == BI_L2 ? -1 : k == BI_RIGHT || k == BI_R2 ? 1 : 0, m = g(P_MODE), np = 0; while (np < 9 && pages[m][np].name) np++;
    int *c = &curs[m][page[m]], n = rows(here()), cur = here()->row[*c];
    if (k == BI_SELECT) { pop = !pop; pop_at = 0; return; }
    if (pop) { int mv = m == M_FX && movable(cur), ln = mv ? 3 : 1, by = atomic_load(&mv_by[cur]);
        if (k == BI_UP || k == BI_DOWN) { pop_at = (pop_at + (k == BI_UP ? ln - 1 : 1)) % ln; return; }
        if (k == BI_A || k == BI_B) { *c = (*c + (k == BI_A ? 1 : n - 1)) % n; pop_at = 0; return; }
        if (k == BI_L1) pop = 0;
        if (pop && (d || k == BI_Y)) {
            if (pop_at == 1) atomic_store(&mv_by[cur], k == BI_Y ? 0 : (by + d + MV_N) % MV_N); else if (pop_at == 2) { float x = atomic_load(&mv_far[cur]) + d * (big ? .1f : .01f); atomic_store(&mv_far[cur], k == BI_Y ? 0 : x < -1 ? -1 : x > 1 ? 1 : x); }
            else if (k == BI_Y) set(cur, usual(cur)); else if (cur == P_PORT) next_port(d); else set(cur, g(cur) + d * fine(cur) * (big ? 10 : 1));
            if (pop_at == 1 && !by && atomic_load(&mv_far[cur]) == 0) atomic_store(&mv_far[cur], .5f);
            dirty = 1; dirty_t = SDL_GetTicks(); if ((int)g(P_MODE) != m) pop = 0; return; } }
    if (k == BI_UP) *c = (*c + n - 1) % n; if (k == BI_DOWN) *c = (*c + 1) % n; if (k == BI_A || k == BI_B) do page[m] = (page[m] + (k == BI_A ? 1 : np - 1)) % np; while (!has(m, page[m]));
    if (d && cur == P_PORT) next_port(d); else if (d) set(cur, g(cur) + d * par[cur].step * (big ? par[cur].step < 1 ? 5 : 12 : 1));
    if (k == BI_Y) set(cur, usual(cur));
    if (k == BI_L1) { if (m) last_mic = m; atomic_store(&val[P_MODE], m ? M_HORN : last_mic); dirty = 1; dirty_t = SDL_GetTicks(); }
    if (k == BI_X && m != M_HORN && cur == P_SAVED && g(P_SAVED) > 0 && atomic_load(&tape.state) == TP_LIVE) phr_want = g(P_SAVED);
    else if (k == BI_X && m != M_HORN && (!by_partials() || atomic_load(&tape.state) != TP_LIVE)) { int s = atomic_load(&tape.state); tp_next(&tape); say(s == TP_LIVE ? "Recording a phrase: X again to play it round" : s == TP_RECORD ? "Playing it round: change anything. X goes back to live" : "Live"); }
    else if (k == BI_X && m == M_FX) { int s = atomic_load(&phrase_is); atomic_fetch_add(&phrase_go, 1); say(s == PR_LIVE ? "Recording a phrase: X again to play it round" : s == PR_RECORD ? "The phrase, round and round: X for live again" : "Live"); }
    if (k == BI_START) { tp_stop(&tape); pthread_mutex_lock(&txm); if (g(P_OUT) > .5f) { pe_off(&mpe, tx, 0); for (int c = 0; c < 16; c++) { uint8_t m[3] = {0xb0 | c, 123, 0}; tx(0, m, 3); } } pthread_mutex_unlock(&txm); for (int i = 0; i < PY_VOICES; i++) atomic_store(&play_hz[i], 0); atomic_store(&play_clear, 1); atomic_store(&panic_, 3); atomic_store(&frozen, 0); say("Silence"); }
}
static void draw_presets(void)
{
    static const char *const what[3] = {"WIND CONTROLLER", "TAKEN APART", "SYNTHESIS"}; if (pre_naming) { np_draw(looks(), 0, 0, W, H); return; } int m = g(P_MODE), at = pre_at[m], n = npre + PRE_TOP, fit = 10, top = at - fit / 2; char t[96]; if (top > n - fit) top = n - fit; if (top < 0) top = 0;
    const int x = 40, y = 40, w = 560, h = 400; gfx_fill(x - 3, y - 3, w + 6, h + 6, ACC); gfx_fill(x, y, w, h, BG); gfx_text(x + 16, y + 10, "PRESETS", ACC, FONT_LARGE); txt(x + 170, y + 17, what[m], DIM);
    for (int i = 0; i < fit && top + i < n; i++) { int k = top + i, q = y + 48 + 28 * i, on = k == at; gfx_fill(x + 8, q, w - 16, 26, on ? 0x2c4047 : PAN); if (on) gfx_fill(x + 8, q, 4, 26, ACC); int cur = k >= PRE_TOP && !strcmp(pre[k - PRE_TOP], pre_now[m]); txt(x + 22, q + 5, k == 0 ? "+ save what you hear now" : k == 1 ? "- as it was before this list" : pre[k - PRE_TOP], k < PRE_TOP ? DIM : cur ? ACC : INK); if (cur) txt(x + w - 110, q + 5, "last used", DIM); }
    if (n > fit) gfx_fill(x + w - 6, y + 48 + 280 * top / n, 4, 280 * fit / n, 0x506065);
    const char *said = note[0] && SDL_GetTicks() - note_t < 2500 ? note : NULL; if (pre_sure) snprintf(t, sizeof t, pre_sure == BI_X + 1 ? "X again: save over %s" : "L1 again: delete %s", at >= PRE_TOP ? pre[at - PRE_TOP] : ""); else if (said) snprintf(t, sizeof t, "%s", said); else strcpy(t, npre ? "" : "None yet. A on the first line keeps this sound."); txt(x + 16, y + 338, t, pre_sure ? HOT : ACC);
    txt(x + 16, y + 370, at < PRE_TOP ? "A choose   B close" : "A load  X save over  Y rename  L1 delete  B close", DIM);
}
/* a button, from the pad, held down or a test: the audio pop-up has them all while it is open, then the update's box, then the page */
static void button(int k, int again)
{
    static const int8_t to[BI_COUNT] = {[BI_UP] = UAP_UP + 1, [BI_DOWN] = UAP_DOWN + 1, [BI_LEFT] = UAP_LEFT + 1, [BI_RIGHT] = UAP_RIGHT + 1, [BI_A] = UAP_A + 1, [BI_B] = UAP_B + 1, [BI_X] = UAP_X + 1, [BI_Y] = UAP_Y + 1, [BI_L1] = UAP_L1 + 1, [BI_R1] = UAP_R1 + 1};
    if (uap_is_open()) { if (to[k] && (!again || k == BI_UP || k == BI_DOWN)) uap_button(to[k] - 1), uap_new = 1; return; }
    if (pre_open) { if (!again || k == BI_UP || k == BI_DOWN || k == BI_LEFT || k == BI_RIGHT || k == BI_L2 || k == BI_R2) pre_press(k), uap_new = 1; return; }       /* (held, it doesn't run through the interfaces) */
    if (again || !upd_key(k)) press(k);
}
/* SELECT: a tap looks closer at a setting, held it opens the presets */
static Uint32 sel_at; static void sel(int down) { if (down) { if (pre_open || uap_is_open()) button(BI_SELECT, 0); else sel_at = SDL_GetTicks() | 1; } else if (sel_at) sel_at = 0, button(BI_SELECT, 0); }
static void sel_tick(void) { if (sel_at && SDL_GetTicks() - sel_at >= UAP_HOLD_MS) sel_at = 0, pre_show(); }
/* what is playing, and how loud it comes and goes: a line at each change and every ten seconds, so that a log tells what was heard */
static int fake_usb;             /* tests: 1 there, 2 gone */
static void told(const UaStatus *u)
{
    static float in_, out_; static Uint32 at, mute; static int was[5] = {-1}, mute_said; static char t[96]; Uint32 n = SDL_GetTicks(); int m = g(P_MODE), now[5] = {m, m ? 0 : (int)g(P_MODEL), (int)g(P_ENGINE), (int)g(P_ENGINE2), atomic_load(&tape.state)}, turned = memcmp(was, now, sizeof now) != 0; float a = atomic_load(&m_in), b = atomic_load(&m_out); if (a > in_) in_ = a; if (b > out_) out_ = b;
    int q = usb_watch(u->key_out, u->out_name, u->out_auto); if (q >= 2) usb_where(); if (q == 1 || q == 2) { snprintf(t, sizeof t, q == 1 ? "%s has left USB" : "%s is back", usb_name); say(t); perf_log("USB", "%s, %s", t, q == 1 ? "as if unplugged. The kernel's last words on it:" : "the kernel:"); kernel_says(); all = 1; }
    if (turned || n - at > 10000) { static const char *const tp[] = {"live", "recording a phrase", "a phrase going round"}; perf_log("PLAY", "%s: %s%s%s, %s | in %.0f dB, out %.0f dB%s", modes[m], m == M_HORN ? pw_name(g(P_MODEL)) : m == M_FX ? engines[now[2]] : "-", m == M_FX && now[3] ? " + " : "", m == M_FX && now[3] ? engines[now[3]] : "", tp[now[4]], 20 * log10f(in_ + 1e-6f), 20 * log10f(out_ + 1e-6f), turned ? " (until this change)" : ""); at = n; in_ = out_ = 0; memcpy(was, now, sizeof was); }
    if (m == M_FX && a > .03f && b < .001f) { if (!mute) mute = n | 1; else if (n - mute > 1500 && !mute_said) mute_said = 1, perf_log("ISSUE", "sound is coming in and nothing goes out: engines %s %.2f, %s; own %.2f; notes from %d", engines[now[2]], g(layer_of(now[2]) >= 0 ? layer_of(now[2]) : P_SYNTH), engines[now[3]], g(P_OWN), (int)g(P_FROM)); } else mute = 0, mute_said = 0;
}
/* MENU: a tap leaves (1), held it opens the audio pop-up */
static int menu(int down) { if (down) { uap_menu_press(SDL_GetTicks()); return 0; } return uap_menu_release(SDL_GetTicks()) == UAP_MENU_QUIT; }
int main(int argc, char **argv)
{
    load(); own_take(); sem_init(&go, 0, 0); pw_init(&syn); fx_init(&fx); pthread_t th;
    if ((argc == 5 || argc == 6) && !strcmp(argv[1], "--file")) {      /* tests: a mono float file through the same two threads; the last: one of the ready-made sounds */
        if (argc == 6) set(P_SOUND, atoi(argv[5]));
        set(P_MODE, atoi(argv[4])); pthread_create(&th, NULL, worker, NULL); FILE *i = fopen(argv[2], "rb"), *o = fopen(argv[3], "wb"); float m[64], s[128], q[384]; while (fread(m, 4, 64, i) == 64) { for (int k = 0; k < 64; k++) s[2 * k] = s[2 * k + 1] = m[k]; process_mc(s, 2, q, 6, 64, 1, 0); fwrite(q, 4, 384, o); usleep(700); } fclose(o); fprintf(stderr, "late %u\n", atomic_load(&late)); return 0; }
    if (getenv("PN_SOUND")) { FILE *f = fopen(getenv("PN_SOUND"), "rb"); if (f) { fseek(f, 0, SEEK_END); sound_n = ftell(f) / 4; rewind(f); if (sound_n > 0) { float *b = malloc(sound_n * 4); if (fread(b, 4, sound_n, f) == (size_t)sound_n) sound = b; } fclose(f); } }
    ua_pin("PN");        /* before any thread: the audio gets cores of its own, and the interfaces move to the newer driver */
    perf_init("PN", NULL); mlockall(MCL_CURRENT | MCL_FUTURE); SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_JOYSTICK) < 0) { fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 1; }
    SDL_ShowCursor(SDL_DISABLE); win = SDL_CreateWindow("Pneuma", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 1024, 768, SDL_WINDOW_SHOWN | (getenv("PN_WINDOWED") ? 0 : SDL_WINDOW_FULLSCREEN)); if (!win) return 1;
    make_screen(1); gfx_target(fb); bi_init("PN"); bi_open_joysticks(); pthread_create(&th, NULL, worker, NULL); pe_init(&mpe); midi_set_raw(raw, NULL); midi_start(getenv("PN_MIDI"), NULL);
    UaConfig ac = {.app = "PN", .process = process, .process_mc = process_mc, .log = perf_log, .settings = "audio.txt", .opened = opened}; ua_start(&ac); uap_set_title("Pneuma"); phr_scan();
    int held[BI_COUNT] = {0}; Uint32 rep = 0; const char *script = getenv("PN_KEYS"); int fr = 0, shot = 0, again = 0;
    for (int go_on = 1; go_on;) { Uint32 t0 = SDL_GetTicks(); SDL_Event e;
        while (SDL_PollEvent(&e)) { if (e.type == SDL_QUIT) go_on = 0; else if (e.type == SDL_AUDIODEVICEADDED || e.type == SDL_AUDIODEVICEREMOVED) ua_event(&e); else if (e.type == SDL_RENDER_TARGETS_RESET) reset = 1; else if (e.type == SDL_RENDER_DEVICE_RESET) reset = 2; else if (e.type == SDL_JOYDEVICEADDED) bi_open_joysticks();
            BiEvent v[8]; int n = bi_event(&e, v, 8); for (int i = 0; i < n; i++) { if (v[i].type == BI_EV_STICK) { atomic_store(&stick[v[i].stick * 2], v[i].x); atomic_store(&stick[v[i].stick * 2 + 1], v[i].y); continue; } held[v[i].button] = v[i].down; if (v[i].button == BI_R1) atomic_store(&frozen, v[i].down && !uap_is_open() && !pre_open); if (v[i].button == BI_MENU) { if (menu(v[i].down)) go_on = 0; continue; } if (v[i].button == BI_SELECT && !uap_menu_held()) { sel(v[i].down); continue; } if (!v[i].down) continue; if (uap_menu_held()) uap_menu_combo(); button(v[i].button, 0); rep = t0 + 350; } }
        uap_menu_tick(SDL_GetTicks()); sel_tick();
        static const int rk[] = {BI_UP, BI_DOWN, BI_LEFT, BI_RIGHT, BI_L2, BI_R2}; if (t0 > rep) for (int i = 0; i < 6; i++) if (held[rk[i]]) button(rk[i], 1), rep = t0 + 50;
        { MidiEv junk[64]; while (midi_poll(junk, 64) == 64) ; } look_ports();
        int nt = ua_tick(); for (int b = 1; b <= UA_NOTE_LAST; b <<= 1) if (nt & b) { char x[96]; say(ua_note_text(b, x, sizeof x)); perf_log("AUDIO", "%s", x); }
        phrases(); if (upd_tick(SDL_GetTicks(), pop || pre_open || uap_is_open() || atomic_load(&phrase_is) == PR_RECORD || atomic_load(&tape.state) == TP_RECORD)) go_on = 0, again = RELAUNCH_STATUS;
        { static int net = 1; if (net && upd_idle()) net = 0, ua_wifi(0); UaStatus s; ua_status(&s); if (fake_usb) snprintf(s.key_out, sizeof s.key_out, "%s", fake_usb == 1 ? "1" : ""), strcpy(s.out_name, "Test, USB Audio"), s.out_auto = 1; told(&s); atomic_store(&in_pair, s.in_pair); atomic_store(&out_pair, s.out_pair); }       /* nothing more to ask GitHub: the audio mode may turn Wi-Fi off */
        draw(); if (script && *script && ++fr > 20 && fr % 6 == 0) { char c = *script++; if (c == '!') { char p[60]; sprintf(p, "shot%d.ppm", shot++); FILE *f = fopen(p, "wb"); if (!f) continue; fprintf(f, "P6 %d %d 255\n", W, H); for (int i = 0; i < W * H; i++) fputc(fb[i] >> 16, f), fputc(fb[i] >> 8, f), fputc(fb[i], f); fclose(f); } else { const char *ks = "udlrabxyLR[]stmf", *q = strchr(ks, c); if (c == 'U') fake_usb = fake_usb == 1 ? 2 : 1; else if (c == 'm' || c == 'n') { if (menu(c == 'm')) go_on = 0; } else if (c == 's' || c == 'S' || c == 'e') { if (c != 'e') sel(1); if (c != 'S') sel(0); } else if (q) button(q - ks, 0); } }
        present(); perf_frame((uint64_t)(SDL_GetTicks() - t0) * 1000); perf_tick(); if (dirty && SDL_GetTicks() - dirty_t > 2000) save(); Uint32 d = SDL_GetTicks() - t0; if (d < 20) SDL_Delay(20 - d); }
    if (dirty) save();
    upd_finish();
    if ((int)g(P_OUT) == S_MPE) { pthread_mutex_lock(&txm); pe_off(&mpe, tx, 0); pthread_mutex_unlock(&txm); }
    ua_stop(); atomic_store(&run, 0); sem_post(&go); pthread_join(th, NULL); midi_stop(); bi_switch_close(); perf_close(); SDL_Quit(); return again;
}
