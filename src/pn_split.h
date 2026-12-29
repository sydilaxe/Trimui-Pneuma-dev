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
} PnParams;
/* what the last frame heard (a frame is 512 samples, 10.7 ms). A voice keeps its slot while its note lasts. */
typedef struct { unsigned frame; int n; float hz[PN_VOICES], amp[PN_VOICES]; float level, bright, throat, air; } PnHeard;
typedef struct Pn Pn;
unsigned pn_size(void);
void pn_init(Pn *);
void pn_panic(Pn *);                       /* silence now: tails, held sound and all */
void pn_process(Pn *, const PnParams *, const float *in, float *outL, float *outR, float *const *feed /* [PN_FEEDS], or 0 */, int n);
const PnHeard *pn_heard(const Pn *);
#endif
