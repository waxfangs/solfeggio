/* SOLFEGGIO WINDOW - the sound: nine exact tones, a headphone beat, a room.
 * No SDL in here, so a PC can test it. snd_render runs on the audio thread: it never
 * allocates, locks, or touches a file. Everything else is called from the main thread,
 * and only sets targets; the audio thread glides to them, so nothing can click. */
#ifndef SOL_SOUND_H
#define SOL_SOUND_H

#define TONES 9
extern const int TONE_HZ[TONES];

enum { VOICE_PURE, VOICE_WARM, VOICE_ORGAN };
enum { EAR_OFF, EAR_QUIET, EAR_LEFT, EAR_RIGHT, EAR_BEAT };    /* the ear test's parts */

void snd_init(int rate);                 /* before the output opens */
void snd_tone(int i, float loud);        /* 0..1: how loud this tone should be */
void snd_breathe(int i, float k);        /* 0..1: Movement's multiplier on top */
void snd_beat(float hz);                 /* the right ear runs this much higher */
void snd_room(float r);                  /* 0..1 */
void snd_voice(int v);
void snd_octave(int down);               /* 0, 1 or 2 octaves lower */
void snd_volume(float v);                /* 0..1 */
void snd_slow(int on);                   /* tones come and go slowly (Movement) */
void snd_play(int on, float fade_secs);
void snd_duck(int on);                   /* a very quick fade, around switching outputs */
void snd_ear(int part);                  /* the left/right test, instead of the window */

void snd_render(float *l, float *r, int frames);

/* A whisper of noise, 96 dB down, on whatever isn't silence. Sound cards round to 16 bits, and a
 * pure tone fading out turns gritty without it. */
void snd_dither(float *x, int frames, unsigned *seed);

typedef struct {
    float glow[TONES];                   /* Movement's multiplier right now, 0..1 */
    int silent;                          /* faded all the way out */
    float peak;                          /* highest sample so far */
    unsigned long long frames;           /* made so far */
    unsigned near_top;                   /* samples the safety curve had to touch (should be 0) */
    unsigned rescues;                    /* times the sound went wrong and was reset (should be 0) */
} SndView;
void snd_view(SndView *v);

/* for tests */
double snd_phase(int i);                 /* where tone i's left ear is in its cycle, 0..1 */
void snd_room_only(float *l, float *r, int frames);   /* run just the room over a buffer */

#endif
