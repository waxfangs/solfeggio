/* SOLFEGGIO WINDOW test: the sound on its own (no SDL needed).
 * Pitch, left/right, clipping, clicks, allocation, and hours of playing, faster than real time.
 *   ./sound_test [hours]     (8 simulated hours unless told otherwise) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "../sound.h"

#define SR 48000
#define BLK 2048
static int fails;
#define CHECK(c, ...) do { int ok_ = (c); printf("  %s ", ok_ ? "ok  " : "FAIL"); printf(__VA_ARGS__); printf("\n"); if (!ok_) fails++; } while (0)

/* any memory call made while the sound is being rendered is a failure */
static int in_audio, audio_allocs;
void *__real_malloc(size_t); void *__real_calloc(size_t, size_t); void *__real_realloc(void *, size_t); void __real_free(void *);
void *__wrap_malloc(size_t n) { if (in_audio) audio_allocs++; return __real_malloc(n); }
void *__wrap_calloc(size_t a, size_t b) { if (in_audio) audio_allocs++; return __real_calloc(a, b); }
void *__wrap_realloc(void *p, size_t n) { if (in_audio) audio_allocs++; return __real_realloc(p, n); }
void __wrap_free(void *p) { if (in_audio) audio_allocs++; __real_free(p); }

/* ---------- a click detector: everything above 12 kHz, where none of the tones reach ----------
 * (the highest overtone is 963 x 8 = 7704 Hz). A click has energy everywhere, so it shows here. */
#define TAPS 255
static double hp[TAPS];
static float hist[2][TAPS]; static int hpos;
static double click_top; static long click_skip;
static void click_init(void)
{
    double fc = 12000.0 / SR;
    for (int i = 0; i < TAPS; i++) {
        int k = i - TAPS / 2;
        double lp = k ? sin(2 * M_PI * fc * k) / (M_PI * k) : 2 * fc;
        double w = 0.35875 - 0.48829 * cos(2 * M_PI * i / (TAPS - 1)) + 0.14128 * cos(4 * M_PI * i / (TAPS - 1)) - 0.01168 * cos(6 * M_PI * i / (TAPS - 1));
        hp[i] = (k ? 0 : 1) - lp * w;
    }
}
static void click_feed(const float *l, const float *r, int n)
{
    for (int i = 0; i < n; i++) {
        hist[0][hpos] = l[i]; hist[1][hpos] = r[i];
        for (int c = 0; c < 2; c++) {
            double s = 0; int p = hpos;
            for (int t = 0; t < TAPS; t++) { s += hp[t] * hist[c][p]; if (--p < 0) p = TAPS - 1; }
            if (click_skip <= 0 && fabs(s) > click_top) click_top = fabs(s);
        }
        if (++hpos == TAPS) hpos = 0;
        click_skip--;
    }
}
static void click_reset(void) { memset(hist, 0, sizeof(hist)); hpos = 0; click_top = 0; click_skip = 0; }

/* ---------- running it ---------- */
static float bl[BLK], br[BLK], top_l, top_r;
static int listen_clicks;
static void run(double secs, float *keep_l, float *keep_r)
{
    long left = (long)(secs * SR), at = 0;
    while (left > 0) {
        int n = left < BLK ? (int)left : BLK;
        in_audio = 1; snd_render(bl, br, n); in_audio = 0;
        for (int i = 0; i < n; i++) {
            if (!isfinite(bl[i]) || !isfinite(br[i])) { top_l = 99; }
            if (fabsf(bl[i]) > top_l) top_l = fabsf(bl[i]);
            if (fabsf(br[i]) > top_r) top_r = fabsf(br[i]);
        }
        if (keep_l) memcpy(keep_l + at, bl, (size_t)n * sizeof(float));
        if (keep_r) memcpy(keep_r + at, br, (size_t)n * sizeof(float));
        if (listen_clicks) click_feed(bl, br, n);
        at += n; left -= n;
    }
}

/* how strong is f in x, with a window that rejects neighbours (needs a few seconds) */
static double strength(const float *x, long n, double f, double *ph)
{
    double re = 0, im = 0, ws = 0;
    for (long i = 0; i < n; i++) {
        double t = (double)i / (n - 1);
        double w = 0.35875 - 0.48829 * cos(2 * M_PI * t) + 0.14128 * cos(4 * M_PI * t) - 0.01168 * cos(6 * M_PI * t);
        double a = 2 * M_PI * fmod(f * (double)i, SR) / SR;
        re += w * x[i] * cos(a); im -= w * x[i] * sin(a); ws += w;
    }
    if (ph) *ph = atan2(im, re);
    return 2 * sqrt(re * re + im * im) / ws;
}
/* the exact frequency near f: compare its phase in two stretches of sound 1 s apart */
static double pitch(const float *x, long n, double f)
{
    double a, b;
    strength(x, n - SR, f, &a); strength(x + SR, n - SR, f, &b);
    double d = b - a - 2 * M_PI * fmod(f, 1.0);
    d -= 2 * M_PI * round(d / (2 * M_PI));
    return f + d / (2 * M_PI);
}
static double db(double x) { return 20 * log10(x > 1e-12 ? x : 1e-12); }
static float eq(int i) { float e = sqrtf(300.f / (float)TONE_HZ[i]); return e < 1 ? e : 1; }
static void fresh(void) { snd_init(SR); snd_beat(0); snd_room(0); snd_voice(0); snd_octave(0); snd_volume(.8f); snd_slow(0); snd_ear(0); snd_duck(0); }

int main(int argc, char **argv)
{
    double hours = argc > 1 ? atof(argv[1]) : 8;
    static float L[SR * 6], R[SR * 6];
    click_init();

    printf("pitch: every tone, octave, voice, with and without the room\n");
    double worst = 0, worst_r = 0; int n = 0, quiet = 0;
    for (int i = 0; i < TONES; i++) for (int o = 0; o < 3; o++) for (int v = 0; v < 3; v++) for (int rm = 0; rm < 2; rm++) {
        double beat = (i + o + v) % 3 == 0 ? 0 : (i * 2 + o + v) % 24 * 0.5 + 0.5;
        fresh(); snd_tone(i, eq(i)); snd_octave(o); snd_voice(v); snd_beat((float)beat); snd_room(rm * .6f); snd_play(1, .5f);
        run(3, NULL, NULL); run(4, L, R);
        double f = (double)TONE_HZ[i] / (1 << o);
        double e = fabs(pitch(L, SR * 4, f) - f), er = fabs(pitch(R, SR * 4, f + beat) - f - beat);
        if (e > worst) worst = e;
        if (er > worst_r) worst_r = er;
        if (strength(L, SR * 4, f, NULL) < .05) quiet++;
        n++;
    }
    CHECK(worst < 0.1 && quiet == 0, "left ear: %d cases, furthest from exact %.6f Hz (allowed 0.1)", n, worst);
    CHECK(worst_r < 0.1, "right ear: exact + the beat, furthest off %.6f Hz", worst_r);

    fresh(); for (int i = 0; i < TONES; i++) snd_tone(i, eq(i));
    snd_play(1, .5f); run(3, NULL, NULL); run(5, L, R);
    worst = 0; for (int i = 0; i < TONES; i++) { double e = fabs(pitch(L, SR * 5, TONE_HZ[i]) - TONE_HZ[i]); if (e > worst) worst = e; }
    CHECK(worst < 0.1, "all nine at once: furthest off %.6f Hz", worst);

    printf("left and right\n");
    fresh(); snd_tone(4, 1); snd_beat(10); snd_room(1); snd_play(1, .5f); run(8, NULL, NULL); run(6, L, R);
    double own = strength(L, SR * 6, 528, NULL), leak = strength(L, SR * 6, 538, NULL);
    double own_r = strength(R, SR * 6, 538, NULL), leak_r = strength(R, SR * 6, 528, NULL);
    CHECK(db(leak / own) < -90 && db(leak_r / own_r) < -90, "with the room full up, the other ear's tone is %.0f / %.0f dB down", db(leak / own), db(leak_r / own_r));
    fresh(); snd_tone(3, 1); snd_play(1, .3f); run(2, NULL, NULL);
    snd_ear(EAR_LEFT); run(1.5, NULL, NULL); run(1, L, R);
    double al = 0, ar = 0; for (int i = 0; i < SR; i++) { al = fmax(al, fabs(L[i])); ar = fmax(ar, fabs(R[i])); }
    CHECK(al > .1 && ar == 0, "ear test, left: left %.2f, right exactly %g", al, ar);
    snd_ear(EAR_RIGHT); run(1.5, NULL, NULL); run(1, L, R);
    al = ar = 0; for (int i = 0; i < SR; i++) { al = fmax(al, fabs(L[i])); ar = fmax(ar, fabs(R[i])); }
    CHECK(ar > .1 && al == 0, "ear test, right: right %.2f, left exactly %g", ar, al);
    snd_ear(EAR_BEAT); run(1, NULL, NULL); run(4, L, R);
    CHECK(fabs(pitch(R, SR * 4, 400) - pitch(L, SR * 4, 396) - 4) < .01, "ear test, beat: 4 Hz apart");
    snd_ear(0); snd_beat(7); run(3, NULL, NULL); snd_beat(0); run(12, NULL, NULL); run(1, L, R);
    int differ = 0; for (int i = 0; i < SR; i++) differ += L[i] != R[i];
    CHECK(differ == 0, "beat back to 0: the ears come back exactly in step");

    printf("the room\n");
    static float il[SR * 14], ir[SR * 14];
    {
        snd_init(SR); memset(il, 0, sizeof(il)); memset(ir, 0, sizeof(ir)); il[0] = ir[0] = 1; snd_room_only(il, ir, SR * 14);
        double late = 0, early = 0, sum[2] = { 0, 0 }; int cnt[2] = { 0, 0 };
        for (long i = SR; i < SR * 2; i++) early += il[i] * (double)il[i];
        for (long i = SR * 5; i < SR * 6; i++) late += il[i] * (double)il[i];
        double t60 = 4 * 60 / (10 * log10(early / late));
        CHECK(t60 > 4.5 && t60 < 7, "dies away in %.1f s (web page about 6)", t60);
        /* the loudest any single steady pitch can come back, over every pitch the app can make */
        double top = 0;
        for (int i = 0; i < TONES; i++) for (int o = 0; o < 3; o++) for (int b = 0; b <= 24; b++) for (int h = 1; h <= 8; h++) {
            if (h > 1 && b % 6) continue;
            double f = ((double)TONE_HZ[i] / (1 << o) + b * .5) * h, re = 0, im = 0, c = cos(2 * M_PI * f / SR), s = sin(2 * M_PI * f / SR), x = 1, y = 0;
            const float *z = b ? ir : il;
            for (long k = 0; k < SR * 10; k++) { re += z[k] * x; im += z[k] * y; double nx = x * c - y * s; y = x * s + y * c; x = nx; }
            double g = sqrt(re * re + im * im); if (g > top) top = g;
            sum[b > 0] += g * g; cnt[b > 0]++;
        }
        CHECK(fabs(sqrt(sum[0] / cnt[0]) - .5) < .08 && fabs(sqrt(sum[1] / cnt[1]) - .5) < .08, "a steady tone comes back at x%.2f left, x%.2f right on average (web page about 0.56)", sqrt(sum[0] / cnt[0]), sqrt(sum[1] / cnt[1]));
        double most = .6 * (.5 + top / 1.7);   /* the bus is never above 0.6, whatever is lit */
        CHECK(most < .95, "even the pitch that rings most (x%.2f) can't reach the top: %.2f at worst", top, most);
    }

    printf("clipping: everything as loud as it goes\n");
    float top = 0; SndView vw;
    for (int v = 0; v < 3; v++) for (int o = 0; o < 3; o++) for (int s = 0; s < 6; s++) {
        fresh(); snd_volume(1); snd_voice(v); snd_octave(o); snd_room(s % 2 ? 1 : .5f); snd_beat(s * 2.4f);
        for (int i = 0; i < TONES; i++) snd_tone(i, s < 2 ? 1.f : s < 4 ? (float)(i / 3 == v) : (float)(i == (v * 3 + o)));
        top_l = top_r = 0; snd_play(1, .05f); run(14, NULL, NULL);
        for (int i = 0; i < TONES; i++) { snd_tone(i, (i + s) % 2); run(.3, NULL, NULL); }
        run(5, NULL, NULL); snd_view(&vw);
        if (top_l > top) top = top_l;
        if (top_r > top) top = top_r;
        if (vw.near_top) { printf("       voice %d octave %d case %d touched the safety curve %u times\n", v, o, s, vw.near_top); fails++; }
    }
    CHECK(top < .95f, "54 loud blends: highest sample %.3f of 1.000, so the safety curve was never needed", top);

    printf("clicks: listening above 12 kHz while everything is changed\n");
    listen_clicks = 1;
    click_reset(); fresh(); snd_tone(4, 1); snd_play(1, .5f); run(2, NULL, NULL);
    for (int i = 0; i < BLK; i++) { bl[i] = i < 900 ? 0.f : .002f; br[i] = 0; }   /* the detector itself: a tiny step */
    double before = click_top; click_feed(bl, br, BLK); double tiny = click_top;
    CHECK(tiny > before * 10 && db(tiny) > -70, "the detector hears a tiny planted click (%.0f dB)", db(tiny));
    click_reset(); fresh();
    srand(7);
    snd_volume(1); snd_room(.4f); for (int i = 3; i < 6; i++) snd_tone(i, eq(i));
    snd_play(1, 1.2f); run(3, NULL, NULL);
    double was = 0; const char *names[] = { "tones", "levels", "volume", "beat", "room", "voice", "octave", "stop/start", "movement", "ear test", "output switch" };
    double by[11] = { 0 };
    for (int k = 0; k < 330; k++) {
        int what = k % 11, t = rand() % TONES; float u = (float)(rand() % 101) / 100;
        click_top = 0;
        switch (what) {
        case 0: snd_tone(t, rand() % 2 ? eq(t) : 0); break;
        case 1: snd_tone(t, u); break;
        case 2: snd_volume(k % 2 ? 1 : u); break;
        case 3: snd_beat(rand() % 3 ? u * 12 : 0); break;
        case 4: snd_room(rand() % 3 ? u : 0); break;
        case 5: snd_voice(rand() % 3); break;
        case 6: snd_octave(rand() % 3); break;
        case 7: snd_play(0, 1.2f); run(rand() % 2 ? .4 : 1.6, NULL, NULL); snd_play(1, 1.2f); break;
        case 8: snd_slow(rand() % 2); for (int i = 0; i < TONES; i++) snd_breathe(i, .15f + .85f * (float)(rand() % 100) / 100); break;
        case 9: snd_ear(1 + rand() % 4); run(1.2, NULL, NULL); snd_ear(1 + rand() % 4); run(.7, NULL, NULL); snd_ear(0); break;
        case 10: snd_duck(1); run(.1, NULL, NULL); snd_duck(0); break;
        }
        run(.9, NULL, NULL);
        if (click_top > by[what]) by[what] = click_top;
        if (click_top > was) was = click_top;
    }
    for (int i = 0; i < 11; i++) printf("       %-14s %.0f dB\n", names[i], db(by[i]));
    CHECK(db(was) < -80, "330 changes: nothing above %.0f dB (a click would be -60 or louder)", db(was));
    snd_play(0, 45); run(46, NULL, NULL); snd_view(&vw);
    CHECK(vw.silent, "the long fade-out ends in silence");
    listen_clicks = 0;

    printf("very quiet sound on a 16-bit sound card (a long fade's last seconds)\n");
    double grit[2]; unsigned seed = 5;
    for (int d = 0; d < 2; d++) {
        for (int i = 0; i < SR * 4; i++) L[i] = (float)(pow(10, -80 / 20.) * sin(2 * M_PI * fmod(528.0 * i / SR, 1)));
        if (d) snd_dither(L, SR * 4, &seed);
        for (int i = 0; i < SR * 4; i++) L[i] = (float)lrintf(L[i] * 32768) / 32768;
        grit[d] = 0; double own4 = strength(L, SR * 4, 528, NULL);
        for (int h = 3; h < 16; h += 2) { double g = strength(L, SR * 4, 528 * h, NULL) / own4; if (g > grit[d]) grit[d] = g; }
    }
    CHECK(db(grit[1]) < -30 && db(grit[1]) < db(grit[0]) - 15, "false overtones: %.0f dB before, %.0f dB now", db(grit[0]), db(grit[1]));
    memset(L, 0, SR * sizeof(float)); snd_dither(L, SR, &seed); double z = 0; for (int i = 0; i < SR; i++) z += fabs(L[i]);
    CHECK(z == 0, "silence stays perfectly silent");

    printf("the long run: %.1f simulated hours, everything wandering\n", hours);
    fresh(); for (int i = 2; i < 6; i++) snd_tone(i, eq(i));
    snd_volume(1); snd_room(.5f); snd_play(1, 1); top_l = top_r = 0;
    clock_t c0 = clock();
    double secs = floor(hours * 3600), done = 0;
    while (done < secs) {
        int t = rand() % TONES;
        snd_slow(1); snd_breathe(t, .15f + .85f * (float)(rand() % 100) / 100); snd_tone(t, rand() % 2 ? eq(t) : 0);
        if (rand() % 20 == 0) snd_voice(rand() % 3);
        if (rand() % 20 == 0) snd_room((float)(rand() % 101) / 100);
        if (rand() % 20 == 0) snd_beat((float)(rand() % 25) / 2);
        double d = secs - done < 5 ? secs - done : 5;
        run(d, NULL, NULL); done += d;
    }
    double cost = (double)(clock() - c0) / CLOCKS_PER_SEC / secs * 100;
    snd_view(&vw);
    double off = 0;
    for (int i = 0; i < TONES; i++) {   /* whole seconds of a whole number of Hz: every phase should be back at exactly 0 */
        double p = snd_phase(i); if (p > .5) p -= 1; if (fabs(p) > off) off = fabs(p);
    }
    CHECK(off < 1e-5, "after %.0f million frames no tone has slipped by more than %.1e of one cycle", (double)vw.frames / 1e6, off);
    CHECK(top_l < .95f && top_r < .95f && vw.near_top == 0 && vw.rescues == 0, "highest sample %.3f, never clipped, never had to restart", fmaxf(top_l, top_r));
    run(3, NULL, NULL); for (int i = 0; i < TONES; i++) { snd_tone(i, eq(i)); snd_breathe(i, 1); } snd_beat(0); snd_voice(0);
    run(15, NULL, NULL); run(5, L, R); worst = 0;
    for (int i = 0; i < TONES; i++) { double e = fabs(pitch(L, SR * 5, TONE_HZ[i]) - TONE_HZ[i]); if (e > worst) worst = e; }
    CHECK(worst < 0.1, "the pitch afterwards: furthest off %.6f Hz", worst);
    printf("       it used %.2f%% of one of this computer's cores\n", cost);
    CHECK(audio_allocs == 0, "the audio thread never asked for memory");
    printf("%s\n", fails ? "SOME FAILED" : "ALL OK");
    return fails != 0;
}
