/* SOLFEGGIO WINDOW - the sound output (see audio.h) */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#ifdef __linux__
#include <pthread.h>
#include <sched.h>
#endif
#include "audio.h"
#include "sound.h"
#include "log.h"

#ifndef PROC_ASOUND
#define PROC_ASOUND "/proc/asound"      /* (tests point this at a pretend one) */
#endif
#define MAX_FRAMES 8192
#define MAX_CARDS 8

typedef struct { char id[32], name[64]; int usb; } Card;

static AudioConfig cfg;
static SDL_AudioDeviceID dev;
static Card open_card;                       /* id "" = the system default */
static float bl[MAX_FRAMES], br[MAX_FRAMES];
static float load;
static int prio;                             /* 0 not asked, 1 realtime, 2 normal */
static int hw_ch, hw_rate;
static double next_try, next_card_look, look_hw_at;
static unsigned long long moved_frames;
static double moved_at;
static int stuck;

static void callback(void *ud, Uint8 *stream, int len)
{
    (void)ud;
#ifdef __linux__
    static __thread int asked;
    if (!asked) {                            /* run ahead of the screen, so it is never kept waiting */
        struct sched_param sp;
        memset(&sp, 0, sizeof(sp));
        sp.sched_priority = 70;
        asked = 1;
        __atomic_store_n(&prio, pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp) == 0 ? 1 : 2, __ATOMIC_RELAXED);
    }
#endif
    Uint64 t0 = SDL_GetPerformanceCounter();
    float *out = (float *)stream;
    int frames = len / (int)(2 * sizeof(float)), n = frames > MAX_FRAMES ? MAX_FRAMES : frames;
    snd_render(bl, br, n);
    static unsigned sl = 1, sd = 77;
    snd_dither(bl, n, &sl); snd_dither(br, n, &sd);
    for (int i = 0; i < n; i++) { out[2 * i] = bl[i]; out[2 * i + 1] = br[i]; }
    if (n < frames) memset(out + 2 * n, 0, (size_t)(frames - n) * 2 * sizeof(float));
    float l = (float)((double)(SDL_GetPerformanceCounter() - t0) / (double)SDL_GetPerformanceFrequency() * cfg.rate / (frames > 0 ? frames : 1));
    float was; __atomic_load(&load, &was, __ATOMIC_RELAXED);
    l = was * .9f + l * .1f;
    __atomic_store(&load, &l, __ATOMIC_RELAXED);
}

/* the sound cards, straight from the kernel: " 1 [Device         ]: USB-Audio - USB Audio Device" */
static int cards(Card *c, int max)
{
    const char *d = SDL_GetCurrentAudioDriver();
    if (!d || strcmp(d, "alsa")) return 0;
    FILE *f = fopen(PROC_ASOUND "/cards", "r");
    if (!f) return 0;
    int n = 0, num; char line[256], drv[32], pcm[96];
    while (n < max && fgets(line, sizeof(line), f)) {
        if (sscanf(line, " %d [%31[^] ] %*[^:]: %31s - %63[^\n]", &num, c[n].id, drv, c[n].name) != 4) continue;
        snprintf(pcm, sizeof(pcm), PROC_ASOUND "/card%d/pcm0p", num);
        if (access(pcm, F_OK) != 0) continue;             /* it can't play */
        c[n].usb = !strncasecmp(drv, "usb", 3);
        n++;
    }
    fclose(f);
    return n;
}

static int best(const Card *c, int n)
{
    if (strcmp(cfg.out, "auto"))
        for (int i = 0; i < n; i++) if (strstr(c[i].name, cfg.out) || strstr(c[i].id, cfg.out)) return i;
    for (int i = 0; i < n; i++) if (c[i].usb) return i;
    return n ? 0 : -1;
}

static int open_out(const Card *c)
{
    SDL_AudioSpec want, have;
    SDL_zero(want);
    want.freq = cfg.rate; want.format = AUDIO_F32SYS; want.channels = 2;
    want.samples = (Uint16)cfg.frames; want.callback = callback;
    char alsa[64];
    if (c) {                                              /* SDL's ALSA driver opens AUDIODEV as its default */
        snprintf(alsa, sizeof(alsa), "plughw:CARD=%s,DEV=0", c->id);
        setenv("AUDIODEV", alsa, 1);
    }
    SDL_AudioDeviceID id = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (c) unsetenv("AUDIODEV");
    if (!id) {
        static char last[200]; char msg[200];             /* note each failure once, not every retry */
        snprintf(msg, sizeof(msg), "%s: %s", c ? alsa : "(default)", SDL_GetError());
        if (strcmp(msg, last)) { nlog("output failed %s", msg); strcpy(last, msg); }
        return 0;
    }
    memset(&open_card, 0, sizeof(open_card));
    if (c) open_card = *c;
    nlog("output open: %s (%s), asked for 2 channels at %d Hz, %d frames", c ? alsa : "(default)", c ? c->name : "system", have.freq, have.samples);
    dev = id; hw_ch = hw_rate = 0; look_hw_at = 0; stuck = 0; moved_at = 0;
    SDL_PauseAudioDevice(dev, 0);
    return 1;
}

static void try_open(void)
{
    Card c[MAX_CARDS];
    int n = cards(c, MAX_CARDS), b = best(c, n);
    if (b >= 0 && open_out(&c[b])) return;
    for (int i = 0; i < n; i++) if (i != b && open_out(&c[i])) return;
    open_out(NULL);
}

static void close_out(void)
{
    if (dev) { SDL_CloseAudioDevice(dev); dev = 0; }
    hw_ch = hw_rate = 0;
}

/* what the hardware is really doing: this is what says stereo or mono */
static void look_hw(void)
{
    char path[96], line[96]; int ch = 0, hz = 0;
    snprintf(path, sizeof(path), PROC_ASOUND "/%s/pcm0p/sub0/hw_params", open_card.id[0] ? open_card.id : "card0");
    FILE *f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof(line), f)) { sscanf(line, "channels: %d", &ch); sscanf(line, "rate: %d", &hz); }
    fclose(f);
    if (ch != hw_ch || hz != hw_rate) nlog("the sound card is running %d channels at %d Hz", ch, hz);
    hw_ch = ch; hw_rate = hz;
}

void audio_start(const AudioConfig *c)
{
    cfg = *c;
    if (cfg.frames < 256) cfg.frames = 256;
    if (cfg.frames > 4096) cfg.frames = 4096;
    if (!cfg.out[0]) snprintf(cfg.out, sizeof(cfg.out), "auto");
    nlog("audio driver: %s", SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "none");
    try_open();
}

void audio_poll(double now)
{
    static int said_prio;
    int p = __atomic_load_n(&prio, __ATOMIC_RELAXED);
    if (p && !said_prio) { nlog("sound thread priority: %s", p == 1 ? "realtime" : "normal"); said_prio = 1; }
    if (!dev) {
        if (now >= next_try) { next_try = now + 2; try_open(); }
        return;
    }
    if (look_hw_at == 0) look_hw_at = now + 1;
    else if (look_hw_at > 0 && now >= look_hw_at) { look_hw(); look_hw_at = -1; }

    SndView v; snd_view(&v);                              /* is sound still being taken? */
    if (v.frames != moved_frames || moved_at == 0) {
        if (stuck) nlog("the output is moving again");
        moved_frames = v.frames; moved_at = now; stuck = 0;
    } else if (now - moved_at > 3 && !stuck) { stuck = 1; nlog("the output has stopped taking sound"); }

    if (now >= next_card_look) {                          /* an adapter plugged in since? */
        next_card_look = now + 3;
        Card c[MAX_CARDS];
        int n = cards(c, MAX_CARDS), b = best(c, n);
        if (b >= 0 && open_card.id[0] && strcmp(c[b].id, open_card.id)) {
            nlog("moving to %s", c[b].name);
            snd_duck(1);
            SDL_Delay((Uint32)(60 + 3000 * cfg.frames / cfg.rate));     /* let the quick fade be heard first */
            close_out(); try_open();
            snd_duck(0);
        }
    }
}

void audio_removed(unsigned id)
{
    if (!dev || id != dev) return;
    nlog("output unplugged");
    close_out(); next_try = 0;
}

void audio_status(AudioStatus *s)
{
    s->ok = dev != 0 && !stuck;
    s->label = open_card.usb ? "adapter" : "Brick";
    s->channels = hw_ch; s->rate = hw_rate;
    __atomic_load(&load, &s->load, __ATOMIC_RELAXED);
}

void audio_stop(void) { close_out(); }
