/* SOLFEGGIO WINDOW - the sound (see sound.h)
 *
 * Pitch: each tone has one phase, kept as a double and wrapped every block, so it is the
 * same after ten hours as after one second. The right ear is the left ear's phase plus one
 * shared "beat" phase that turns at 0 to 12 Hz: the left ear is always exact.
 * Overtones are worked out from the sine and cosine of that phase, not from a table. */
#include <math.h>
#include <string.h>
#include <stdint.h>
#if defined(__x86_64__)
#include <xmmintrin.h>
#endif
#include "sound.h"

const int TONE_HZ[TONES] = { 174, 285, 396, 417, 528, 639, 741, 852, 963 };

#define SUB 64                       /* the sound is made in blocks of up to this many frames */
#define HARM 8
#define EAR_HZ 396.0                 /* the ear test's tone, and its beat */
#define EAR_BEAT_HZ 4.0

static double sr = 48000;

/* ---------- targets: written by the main thread, read by the audio thread ---------- */
static struct {
    float loud[TONES], breathe[TONES], beat, room, volume, fade;
    int voice, octave, slow, play, duck, ear;
} tg;
#define PUT(field, val) do { __typeof__(field) v_ = (val); __atomic_store(&(field), &v_, __ATOMIC_RELAXED); } while (0)
static inline float getf(const float *p) { float v; __atomic_load(p, &v, __ATOMIC_RELAXED); return v; }
static inline int geti(const int *p) { return __atomic_load_n(p, __ATOMIC_RELAXED); }
static float unit(float v) { return v > 0.f ? (v < 1.f ? v : 1.f) : 0.f; }   /* also catches NaN */

void snd_tone(int i, float v) { if (i >= 0 && i < TONES) PUT(tg.loud[i], unit(v)); }
void snd_breathe(int i, float k) { if (i >= 0 && i < TONES) PUT(tg.breathe[i], unit(k)); }
void snd_beat(float hz) { PUT(tg.beat, unit(hz / 12.f) * 12.f); }
void snd_room(float r) { PUT(tg.room, unit(r)); }
void snd_voice(int v) { PUT(tg.voice, v < 0 ? 0 : v > 2 ? 2 : v); }
void snd_octave(int d) { PUT(tg.octave, d < 0 ? 0 : d > 2 ? 2 : d); }
void snd_volume(float v) { PUT(tg.volume, unit(v)); }
void snd_slow(int on) { PUT(tg.slow, on != 0); }
void snd_play(int on, float secs) { PUT(tg.fade, secs < 0.05f ? 0.05f : secs); PUT(tg.play, on != 0); }
void snd_duck(int on) { PUT(tg.duck, on != 0); }
void snd_ear(int part) { PUT(tg.ear, part); }

/* ---------- where the audio thread is now ---------- */
static double phase[TONES];
static double oct_now = 1.0;         /* 1, 1/2 or 1/4, and what's between while it glides */
static double beat_now, beat_phase;
static float loud[TONES], breathe[TONES];
static float amp[HARM];              /* the voice's overtones, peak of the whole wave = 1 */
static float voice_amp[3][HARM];
static float dry, wet, volume, duck = 1.f;
static float env;                    /* 0 stopped .. 1 playing; its cube is the fade */
static double ear_phase, ear_beat;
static float ear_l, ear_r, ear_env = 1.f;
static int room_used;
static float room_door;                /* the way in opens gently after the room was empty */

static float v_glow[TONES], v_peak;
static int v_silent = 1;
static unsigned long long v_frames;
static unsigned v_near, v_rescue;

/* ease x toward t; time constant tau seconds; lands exactly */
static inline float ease(float x, float t, float tau, int n)
{
    float d = t - x;
    if (fabsf(d) < 1e-5f) return t;
    return x + d * (1.f - expf(-(float)n / (tau * (float)sr)));
}

/* ---------- one ear of one tone ---------- */
/* adds (g0..g1) * wave to out. p, dp, ddp: phase in cycles, its speed, its speed's change. */
static void osc_add(float *restrict out, double p, double dp, double ddp, int n,
                    const float *a0, const float *a1, int harm, float g0, float g1)
{
    float s[SUB], c2[SUB], b1[SUB], b2[SUB];
    float dg = (g1 - g0) / (float)n, inv = 1.f / (float)n;
    for (int i = 0; i < n; i++) {
        double q = p + (dp + 0.5 * ddp * i) * i;
        q -= (double)(int)q;                        /* q is never negative here */
        float x = 3.14159265358979f * (float)(q - 0.5);   /* half the angle, so -pi/2..pi/2 */
        float y = x * x;
        float sn = x * (1.f + y * (-1.f/6 + y * (1.f/120 + y * (-1.f/5040 + y * (1.f/362880 - y * (1.f/39916800))))));
        float cs = 1.f + y * (-0.5f + y * (1.f/24 + y * (-1.f/720 + y * (1.f/40320 + y * (-1.f/3628800 + y * (1.f/479001600))))));
        s[i] = -2.f * sn * cs;                      /* sin(2 pi q): the half turn taken off above flips it */
        c2[i] = -2.f * (1.f - 2.f * sn * sn);       /* 2 cos(2 pi q) */
    }
    if (harm == 1) {
        for (int i = 0; i < n; i++) out[i] += s[i] * (g0 + dg * (float)i);
        return;
    }
    /* Clenshaw's sum of a[k] sin(k x): exact overtones for a few multiplies each */
    memset(b1, 0, sizeof(b1)); memset(b2, 0, sizeof(b2));
    for (int k = harm - 1; k >= 0; k--) {
        float a = a0[k], da = (a1[k] - a0[k]) * inv;
        for (int i = 0; i < n; i++) {
            float t = a + da * (float)i + c2[i] * b1[i] - b2[i];
            b2[i] = b1[i]; b1[i] = t;
        }
    }
    for (int i = 0; i < n; i++) out[i] += s[i] * b1[i] * (g0 + dg * (float)i);
}

/* ---------- the room: one for each ear, sharing nothing ----------
 * Sixteen long echoes feeding each other, five or six seconds to die away. Nothing in it
 * moves, so it can't change a pitch. Every echo is longer than SUB, so it runs in blocks. */
#define LINES 16
#define LINE_MAX 16384
#define DIFF 3
#define DIFF_MAX 1024
static const int LEN[2][LINES] = {     /* primes, chosen so no single pitch booms */
    { 5003, 5417, 5861, 6311, 6823, 7393, 7993, 8641, 9319, 10061, 10883, 11743, 12697, 13723, 14831, 16033 },
    { 5003, 5309, 5783, 6359, 6659, 7393, 7753, 8627, 9413, 9851, 10589, 11549, 12487, 13249, 14479, 15493 },
};
static const int DLEN[2][DIFF] = { { 241, 443, 811 }, { 263, 467, 787 } };
static const float ROOM_LEVEL[2] = { .0929f, .0865f };   /* a steady tone comes back about half as loud */
#define ROOM_SECS 5.5f

typedef struct {
    float line[LINES][LINE_MAX], diff[DIFF][DIFF_MAX];
    float lp[LINES], keep[LINES];
    unsigned w;
} Room;
static Room room[2];

static void room_clear(void)
{
    for (int e = 0; e < 2; e++) {
        memset(room[e].line, 0, sizeof(room[e].line));
        memset(room[e].diff, 0, sizeof(room[e].diff));
        memset(room[e].lp, 0, sizeof(room[e].lp));
    }
}

static void room_run(int ear, const float *restrict in, float *restrict out, int n)
{
    Room *m = &room[ear];
    float x[SUB], t[LINES][SUB];
    memcpy(x, in, (size_t)n * sizeof(float));
    for (int d = 0; d < DIFF; d++) {                /* smear the way in, so changes don't echo */
        float *b = m->diff[d];
        unsigned r = m->w - (unsigned)DLEN[ear][d];
        for (int i = 0; i < n; i++) {
            float old = b[(r + (unsigned)i) & (DIFF_MAX - 1)];
            float v = x[i] - 0.6f * old;
            b[(m->w + (unsigned)i) & (DIFF_MAX - 1)] = v;
            x[i] = old + 0.6f * v;
        }
    }
    memset(out, 0, (size_t)n * sizeof(float));
    for (int k = 0; k < LINES; k++) {
        const float *b = m->line[k];
        unsigned r = m->w - (unsigned)LEN[ear][k];
        float lp = m->lp[k], g = m->keep[k], sgn = (k * 7 & 4) ? -1.f : 1.f;
        for (int i = 0; i < n; i++) {
            float v = b[(r + (unsigned)i) & (LINE_MAX - 1)];
            lp += (v - lp) * 0.86f;                 /* the walls take a little off the top */
            t[k][i] = lp * g;
            out[i] += lp * sgn;
        }
        m->lp[k] = fabsf(lp) < 1e-20f ? 0.f : lp;
    }
    for (int h = 1; h < LINES; h *= 2)              /* mix every echo into every other */
        for (int k = 0; k < LINES; k++) {
            if (k & h) continue;
            float *a = t[k], *b = t[k + h];
            for (int i = 0; i < n; i++) { float p = a[i], q = b[i]; a[i] = p + q; b[i] = p - q; }
        }
    for (int k = 0; k < LINES; k++) {
        float *b = m->line[k];
        for (int i = 0; i < n; i++) b[(m->w + (unsigned)i) & (LINE_MAX - 1)] = t[k][i] * 0.25f + x[i];
    }
    for (int i = 0; i < n; i++) out[i] *= ROOM_LEVEL[ear];
    m->w += (unsigned)n;
}

void snd_room_only(float *l, float *r, int frames)
{
    float t[SUB];
    for (int at = 0; at < frames; at += SUB) {
        int n = frames - at < SUB ? frames - at : SUB;
        room_run(0, l + at, t, n); memcpy(l + at, t, (size_t)n * sizeof(float));
        room_run(1, r + at, t, n); memcpy(r + at, t, (size_t)n * sizeof(float));
    }
}

/* ---------- start ---------- */
void snd_init(int rate)
{
    sr = rate > 0 ? rate : 48000;
    /* the web page's three voices, each scaled so its wave peaks at 1 (as browsers do) */
    static const float RECIPE[3][HARM] = {
        { 1 }, { 1, .28f, .12f, .05f }, { 1, .5f, .3f, .25f, 0, .12f, 0, .1f } };
    for (int v = 0; v < 3; v++) {
        double top = 0;
        for (int i = 0; i < 8192; i++) {
            double s = 0;
            for (int k = 0; k < HARM; k++) s += RECIPE[v][k] * sin(2 * M_PI * (k + 1) * i / 8192.0);
            if (fabs(s) > top) top = fabs(s);
        }
        for (int k = 0; k < HARM; k++) voice_amp[v][k] = (float)(RECIPE[v][k] / top);
    }
    memcpy(amp, voice_amp[0], sizeof(amp));
    for (int e = 0; e < 2; e++)
        for (int k = 0; k < LINES; k++) room[e].keep[k] = powf(10.f, (float)(-3.0 * LEN[e][k] / (ROOM_SECS * sr)));
    room_clear();
    for (int i = 0; i < TONES; i++) { phase[i] = 0; loud[i] = 0; breathe[i] = 1; PUT(tg.loud[i], 0.f); PUT(tg.breathe[i], 1.f); }
    oct_now = 1; beat_now = beat_phase = 0; dry = 1; wet = 0; volume = 0; env = 0; duck = 1; ear_l = ear_r = 0; ear_env = 1;
    room_used = 0; room_door = 0; v_silent = 1; v_frames = 0; v_near = v_rescue = 0; v_peak = 0;
}

/* ---------- the audio thread ---------- */
static void block(float *restrict L, float *restrict R, int n)
{
    int playing = geti(&tg.play), slow = geti(&tg.slow), ear = geti(&tg.ear), voice = geti(&tg.voice);
    float secs = (float)n / (float)sr;

    memset(L, 0, (size_t)n * sizeof(float));
    memset(R, 0, (size_t)n * sizeof(float));

    float volume_to = powf(getf(&tg.volume), 1.5f);
    float room_to = getf(&tg.room), duck_to = geti(&tg.duck) ? 0.f : 1.f;
    double oct_to = 1.0 / (1 << geti(&tg.octave)), beat_to = getf(&tg.beat);

    /* fully stopped: nothing is heard, so jump to wherever things should be next time */
    int asleep = env <= 0.f && !playing;
    if (asleep) {
        for (int i = 0; i < TONES; i++) { loud[i] = getf(&tg.loud[i]); breathe[i] = getf(&tg.breathe[i]); }
        memcpy(amp, voice_amp[voice], sizeof(amp));
        oct_now = oct_to; beat_now = beat_to;
        dry = 1.f - room_to * 0.5f; wet = room_to / 1.7f; volume = volume_to;
        if (room_used) { room_clear(); room_used = 0; room_door = 0; }
        if (beat_to == 0) beat_phase = 0;
    }

    float env0 = env, duck0 = duck, vol0 = volume, dry0 = dry, wet0 = wet, ear0 = ear_env;
    float step = secs / getf(&tg.fade);
    env = playing ? fminf(1.f, env + step) : fmaxf(0.f, env - step);
    duck = duck_to > duck ? fminf(1.f, duck + secs / 0.03f) : fmaxf(duck_to, duck - secs / 0.03f);
    ear_env = ear ? fmaxf(0.f, ear_env - secs / 0.4f) : fminf(1.f, ear_env + secs / 0.8f);

    if (!asleep) {
        volume = ease(volume, volume_to, .15f, n);
        dry = ease(dry, 1.f - room_to * 0.5f, .3f, n);
        wet = ease(wet, room_to / 1.7f, .3f, n);

        /* the octave and the beat glide; the phase never jumps */
        double oct0 = oct_now, beat0 = beat_now, k = 1.0 - (double)expf((float)(-n / (0.08 * sr)));
        oct_now += (oct_to - oct_now) * k;
        if (fabs(oct_to - oct_now) < 1e-9) oct_now = oct_to;
        beat_now += (beat_to - beat_now) * k;
        if (fabs(beat_to - beat_now) < 1e-7) beat_now = beat_to;
        double bp0 = beat_phase, bdp = beat0 / sr, bddp = (beat_now - beat0) / sr / n;
        if (beat_now == 0 && beat0 == 0 && beat_phase != 0) {
            /* beat switched off: bring the two ears gently back in step */
            double off = beat_phase > 0.5 ? beat_phase - 1.0 : beat_phase, to = off * (double)expf((float)(-n / (0.6 * sr)));
            if (fabs(to) < 1e-7) to = 0;
            bp0 = off < 0 ? off + 1.0 : off;
            bdp = (to - off) / n; bddp = 0;
        }

        float amp1[HARM];
        int harm = 1;
        for (int h = 0; h < HARM; h++) {
            amp1[h] = ease(amp[h], voice_amp[voice][h], .15f, n);
            if (h && (amp[h] != 0.f || amp1[h] != 0.f)) harm = HARM;
        }
        if (harm == 1 && (amp[0] != 1.f || amp1[0] != 1.f)) harm = 2;

        /* The bus follows the tones' own levels, so however many are lit, and at every moment
         * of a fade, they add up to no more than 0.6. */
        float next[TONES], nb[TONES], sum0 = 0, sum1 = 0;
        for (int i = 0; i < TONES; i++) {
            next[i] = ease(loud[i], getf(&tg.loud[i]), slow ? 1.5f : .3f, n);
            nb[i] = ease(breathe[i], getf(&tg.breathe[i]), 1.5f, n);
            sum0 += loud[i]; sum1 += next[i];
        }
        float bus0 = .6f / (sum0 > 1.f ? sum0 : 1.f), bus1 = .6f / (sum1 > 1.f ? sum1 : 1.f);

        int same = beat_now == 0 && beat0 == 0 && beat_phase == 0;   /* both ears identical: do it once */
        for (int i = 0; i < TONES; i++) {
            double dp = TONE_HZ[i] / sr * oct0, ddp = TONE_HZ[i] / sr * (oct_now - oct0) / n;
            float g0 = loud[i] * breathe[i] * bus0, g1 = next[i] * nb[i] * bus1;
            if (g0 != 0.f || g1 != 0.f) {
                osc_add(L, phase[i], dp, ddp, n, amp, amp1, harm, g0, g1);
                /* + 1 keeps the phase positive while the beat unwinds */
                if (!same) osc_add(R, phase[i] + bp0 + 1.0, dp + bdp, ddp + bddp, n, amp, amp1, harm, g0, g1);
            }
            phase[i] += (dp + 0.5 * ddp * n) * n;
            phase[i] -= floor(phase[i]);
            loud[i] = next[i]; breathe[i] = nb[i];
        }
        if (same) memcpy(R, L, (size_t)n * sizeof(float));
        else {
            beat_phase = bp0 + (bdp + 0.5 * bddp * n) * n;
            beat_phase -= floor(beat_phase);
            if (beat_phase < 1e-9 || beat_phase > 1.0 - 1e-9) { if (beat_now == 0) beat_phase = 0; }
        }
        memcpy(amp, amp1, sizeof(amp));

        float echo[2][SUB];
        int use = wet0 > 0.f || wet > 0.f;
        if (use) {
            float in[2][SUB], d0 = room_door, d1 = fminf(1.f, d0 + secs / .5f), dk = (d1 - d0) / (float)n;
            for (int i = 0; i < n; i++) {
                float g = d0 + dk * (float)i; g = g * g * (3.f - 2.f * g);
                in[0][i] = L[i] * g; in[1][i] = R[i] * g;
            }
            room_door = d1;
            room_run(0, in[0], echo[0], n);
            room_run(1, in[1], echo[1], n);
            room_used = 1;
        } else if (room_used) { room_clear(); room_used = 0; room_door = 0; }

        float m0 = env0 * env0 * env0 * vol0 * ear0, m1 = env * env * env * volume * ear_env, inv = 1.f / (float)n;
        for (int i = 0; i < n; i++) {
            float f = (float)i * inv, m = m0 + (m1 - m0) * f;
            float d = (dry0 + (dry - dry0) * f) * m, w = use ? (wet0 + (wet - wet0) * f) * m : 0.f;
            L[i] = L[i] * d + (use ? echo[0][i] * w : 0.f);
            R[i] = R[i] * d + (use ? echo[1][i] * w : 0.f);
        }
    }

    /* the ear test: one tone, sent to one side only. The other side gets true silence. */
    if (ear || ear_l > 0.f || ear_r > 0.f) {
        float v = powf(fmaxf(getf(&tg.volume), .25f), 1.5f) * .6f;    /* heard even if the volume is at 0 */
        float ready = ear_env <= 0.f ? 1.f : 0.f;                     /* once the window has faded */
        float l1 = ease(ear_l, (ear == EAR_LEFT || ear == EAR_BEAT) ? v * ready : 0.f, .04f, n);
        float r1 = ease(ear_r, (ear == EAR_RIGHT || ear == EAR_BEAT) ? v * ready : 0.f, .04f, n);
        const float *one = voice_amp[0];
        double b = ear == EAR_BEAT ? EAR_BEAT_HZ / sr : 0;
        if (ear_l > 0.f || l1 > 0.f) osc_add(L, ear_phase, EAR_HZ / sr, 0, n, one, one, 1, ear_l, l1);
        if (ear_r > 0.f || r1 > 0.f) osc_add(R, ear_phase + ear_beat, EAR_HZ / sr + b, 0, n, one, one, 1, ear_r, r1);
        ear_phase += EAR_HZ / sr * n; ear_phase -= floor(ear_phase);
        ear_beat += b * n; ear_beat -= floor(ear_beat);
        ear_l = l1; ear_r = r1;
    }

    /* the last step: the quick fade for switching outputs, and a safety curve that is never
     * reached in normal use (below 0.95 it does nothing at all) but makes clipping impossible */
    float top = 0, check = 0, dd = (duck - duck0) / (float)n;
    unsigned near = 0;
    for (int i = 0; i < n; i++) {
        float d = duck0 + dd * (float)i, a = L[i] * d, b = R[i] * d;
        float fa = fabsf(a), fb = fabsf(b);
        if (fa > .95f) { a = copysignf(.95f + .049f * (1.f - 1.f / (1.f + (fa - .95f) * 20.f)), a); near++; }
        if (fb > .95f) { b = copysignf(.95f + .049f * (1.f - 1.f / (1.f + (fb - .95f) * 20.f)), b); near++; }
        if (fa > top) top = fa;
        if (fb > top) top = fb;
        check += fa + fb;
        L[i] = a; R[i] = b;
    }
    if (!(check < 1e6f)) {               /* something went badly wrong (not a number): start clean */
        memset(L, 0, (size_t)n * sizeof(float)); memset(R, 0, (size_t)n * sizeof(float));
        room_clear(); room_used = 0; room_door = 0;
        for (int i = 0; i < TONES; i++) { loud[i] = 0; breathe[i] = 1; phase[i] = 0; }
        memcpy(amp, voice_amp[voice], sizeof(amp));
        oct_now = oct_to; beat_now = beat_to; beat_phase = 0; volume = volume_to; dry = 1; wet = 0; env = 0;
        ear_l = ear_r = 0; ear_phase = ear_beat = 0; top = 0;
        __atomic_fetch_add(&v_rescue, 1, __ATOMIC_RELAXED);
    }
    if (near) __atomic_fetch_add(&v_near, near, __ATOMIC_RELAXED);
    if (top > getf(&v_peak)) PUT(v_peak, top);
    for (int i = 0; i < TONES; i++) PUT(v_glow[i], breathe[i]);
    PUT(v_silent, env <= 0.f && ear_l <= 0.f && ear_r <= 0.f);
    __atomic_fetch_add(&v_frames, (unsigned long long)n, __ATOMIC_RELAXED);
}

void snd_render(float *l, float *r, int frames)
{
    /* let vanishingly small numbers be zero: they are slow, and silent anyway */
#if defined(__aarch64__)
    uint64_t was; __asm__ volatile("mrs %0, fpcr" : "=r"(was));
    __asm__ volatile("msr fpcr, %0" : : "r"(was | (1ull << 24)));
#elif defined(__x86_64__)
    unsigned was = _mm_getcsr(); _mm_setcsr(was | 0x8040);
#endif
    for (int at = 0; at < frames; at += SUB) block(l + at, r + at, frames - at < SUB ? frames - at : SUB);
#if defined(__aarch64__)
    __asm__ volatile("msr fpcr, %0" : : "r"(was));
#elif defined(__x86_64__)
    _mm_setcsr(was);
#endif
}

void snd_dither(float *x, int n, unsigned *seed)
{
    unsigned r = *seed;
    for (int i = 0; i < n; i++) {
        r = r * 1664525u + 1013904223u; float a = (float)(r >> 16);
        r = r * 1664525u + 1013904223u; float b = (float)(r >> 16);
        if (x[i] != 0.f) x[i] += (a - b) * (1.f / 65536.f / 32768.f);
    }
    *seed = r;
}

void snd_view(SndView *v)
{
    for (int i = 0; i < TONES; i++) v->glow[i] = getf(&v_glow[i]);
    v->silent = geti(&v_silent);
    v->peak = getf(&v_peak);
    v->frames = __atomic_load_n(&v_frames, __ATOMIC_RELAXED);
    v->near_top = __atomic_load_n(&v_near, __ATOMIC_RELAXED);
    v->rescues = __atomic_load_n(&v_rescue, __ATOMIC_RELAXED);
}
double snd_phase(int i) { return phase[i]; }
