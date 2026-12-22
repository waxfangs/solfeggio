/* SOLFEGGIO WINDOW - the sound output, through SDL. Cut down from FERRIC and DWELL's: it only
 * plays, never opens an input. Plays to a USB adapter if one is plugged in, otherwise the
 * Brick's own jack, and moves by itself when an adapter comes or goes. */
#ifndef SOL_AUDIO_H
#define SOL_AUDIO_H

typedef struct {
    int rate;                /* 48000 */
    int frames;              /* buffer size, 256..4096 */
    char out[96];            /* "auto", or part of a sound card's name */
} AudioConfig;

typedef struct {
    int ok;                  /* open, and the sound card is taking sound */
    const char *label;       /* "Brick" or "adapter" */
    int channels, rate;      /* what the hardware really runs at, read from the kernel; 0 = unknown */
    float load;              /* 0..1 of the time there is */
} AudioStatus;

void audio_start(const AudioConfig *c);     /* after SDL_Init */
void audio_poll(double now);                /* main loop */
void audio_removed(unsigned id);            /* SDL says a device has gone */
void audio_status(AudioStatus *s);
void audio_stop(void);
#endif
