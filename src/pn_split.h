/* pn_split - takes a wind instrument (or a voice) apart into tone, breath and body, live.
 * Mono in, stereo out, 48 kHz float. No allocation, no locks and no files in pn_process. */
#ifndef PN_SPLIT_H
#define PN_SPLIT_H
#define PN_RATE 48000
#define PN_N 2048            /* split window: also the delay from input to output, 42.7 ms */
#define PN_HOP 512
#define PN_WINDOW 4096           /* pitch window; its centre sits where the output is */
#define PN_VOICES 4
/* mono feeds beside the mix, all in time with it: one to a pedal */
enum { PN_TONE, PN_BREATH, PN_REPL, PN_DRY, PN_FEEDS };
enum { PN_BOW, PN_REED, PN_GLASS, PN_NSOURCES };
typedef struct {
    float body;    /* -1 larger .. 0 as played .. +1 smaller */
    float air;     /* 0 tone only .. 0.5 both .. 1 breath only */
    float source;  /* 0 own sound .. 1 the replacement */
    int   kind;    /* PN_BOW, PN_REED, PN_GLASS */
    float drone;   /* Hz: 0 follows the notes played, else the source holds this note and its fifth */
    float hall;    /* 0..1 long reverb on the breath alone */
    float gate;    /* linear input level under which nothing is made; 0 is off */
    int   freeze;  /* 1 holds the moment */
    int   listen;  /* 1: only hear, make no sound */
    float hiss;    /* 0..1: how much of the sound is an s, from who hears it sooner (pn_hiss); mute: and no voice is under it. Then no note, and the rest stays as it was */
    int   mute;
    float note;    /* Hz: the note, from who follows the one there is more closely (pn_track); 0: as heard here */
    float marks;   /* how readily the formants move; 0: the usual, 1 */
    float per, dark, light;        /* a scale for the brightness that stays, in octaves of overtones over the note: how many fewer for each octave the note is higher, and
                      where dark and bright are for this kind of instrument (at A2). Dark and light both 0: it learns the player's */
} PnParams;
/* what the last frame heard (a frame is 512 samples, 10.7 ms). A voice keeps its slot while its note lasts. */
typedef struct { unsigned frame; int n; float hz[PN_VOICES], amp[PN_VOICES]; float level, bright, throat, air, form[2], sure, hiss, shine[PN_VOICES]; } PnHeard;       /* hiss: PnParams' own; throat: how bright the middle, 350 to 3200 Hz, is; bright: how far the overtones reach, for that note, against what this player's do. form: the first two formants, Hz (jaw and tongue, in a voice); they stay where they were in silence */
typedef struct Pn Pn;
unsigned pn_size(void);
void pn_init(Pn *);
void pn_panic(Pn *);                       /* silence now: tails, held sound and all */
void pn_process(Pn *, const PnParams *, const float *in, float *outL, float *outR, float *const *feed /* [PN_FEEDS], or 0 */, int n);
const PnHeard *pn_heard(const Pn *);
void pn_shine(Pn *, const PnParams *, PnHeard *);      /* how bright each of its notes is by itself (h->shine), on the scale of h->bright: once a frame, with the notes as they are to be */
int pn_pick(const float *hz, float *amp, int n, float *notes, float *amps);      /* the notes behind a set of partials, up to PN_VOICES; amp is used up */
#define PN_PARTIALS 48
#define PN_NBANDS 16                   /* half octaves from PN_NLOW */
#define PN_NLOW 70.f
int pn_partials(const Pn *, float *hz, float *amp, float *noise, float *rms);      /* what the last frame is made of: partials, lowest first (amplitudes), and breath by band (rms); and how loud it was */
void pn_harmonics(const Pn *, float hz, float *amp, int n);    /* how strong the last frame is at hz, 2 hz, 3 hz ... */
void pn_bands(const Pn *, float *out, int n, float lo_hz, float hi_hz);      /* the spectrum of the last frame, for a picture: 0..1 is 72 dB */
#endif
