/* SOLFEGGIO WINDOW - the screen and the buttons (see ui.h) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <unistd.h>
#include "ui.h"
#include "sound.h"

static const char *MEANING[TONES] = {
    "Easing pain", "Mending", "Letting go of guilt and fear", "Undoing, and change", "Transformation, miracles, love",
    "Connection", "Expression and solutions", "Returning to spirit", "Oneness, the \"God frequency\"" };
static const struct { const char *name; int n, t[6]; const char *say; } PRESET[] = {
    { "Low trio", 3, { 0, 1, 2 }, "174, 285 and 396. Each 111 Hz apart." },
    { "Middle trio", 3, { 3, 4, 5 }, "417, 528 and 639. Each 111 Hz apart." },
    { "High trio", 3, { 6, 7, 8 }, "741, 852 and 963. Bright: try an octave lower." },
    { "Original six", 6, { 2, 3, 4, 5, 6, 7 }, "The six tones Puleo first described." },
    { "528 alone", 1, { 4 }, "The one called the love or miracle frequency." },
    { "Rub", 2, { 2, 3 }, "396 against 417. They flutter 21 times a second." } };
#define PRESETS 6
static const int TIMER[] = { 0, 10, 20, 45 }, BLANK[] = { 1, 2, 5, 0 };
static const char *VOICE[] = { "Pure", "Warm", "Organ" }, *OCTAVE[] = { "As written", "1 down", "2 down" },
                  *MOVE[] = { "Still", "Drift", "Chance" };

/* ---------- what is remembered (state.txt) ---------- */
static struct {
    int on[TONES], n_on;             /* the lit tones, oldest first (Chance lets the oldest go) */
    int lv[TONES];                   /* 0..100 */
    int vol, beat2, room;            /* beat in half Hz */
    int voice, oct, move, blank;     /* blank: index into BLANK */
    int preset, sel, tested;
} S;

static int playing, timer;           /* timer: index into TIMER; never remembered */
static double timer_end, next_move;
static float breathe[TONES];
static double save_at;

enum { WINDOW, PANEL, EAR };
static int screen, row, ear_step;
enum { R_VOLUME, R_BEAT, R_ROOM, R_VOICE, R_OCTAVE, R_MOVE, R_TIMER, R_BLANK, R_EAR, ROWS };

static double t_now, last_press;
static int light = LIGHT_ON;
static double peek_until;            /* the screen is off, but showing how to wake it */
static int held[B_COUNT], swallow[B_COUNT], x_down;
static double repeat_at[B_COUNT];
static char toast1[64], toast2[96];
static double toast_end;
static int dirty_all = 1;

static uint32_t rng = 1;
static float rnd(float a, float b)
{
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    return a + (b - a) * (float)(rng >> 8) / 16777216.f;
}
static int pick(int n) { int k = (int)rnd(0, (float)n); return k < 0 ? 0 : k >= n ? n - 1 : k; }
static int clampi(int v, int a, int b) { return v < a ? a : v > b ? b : v; }

static int lit(int i) { for (int k = 0; k < S.n_on; k++) if (S.on[k] == i) return 1; return 0; }
static void light_tone(int i) { if (!lit(i) && S.n_on < TONES) S.on[S.n_on++] = i; }
static void unlight(int i)
{
    int n = 0;
    for (int k = 0; k < S.n_on; k++) if (S.on[k] != i) S.on[n++] = S.on[k];
    S.n_on = n;
}
static double hz(int i) { return (double)TONE_HZ[i] / (1 << S.oct); }
static void hz_text(char *out, size_t n, int i)      /* 528, 43.5, 71.25: only the decimals it needs */
{
    snprintf(out, n, "%.2f", hz(i));
    char *e = out + strlen(out);
    while (e[-1] == '0') *--e = 0;
    if (e[-1] == '.') *--e = 0;
}

static void toast(const char *a, const char *b)
{
    snprintf(toast1, sizeof(toast1), "%s", a);
    snprintf(toast2, sizeof(toast2), "%s", b ? b : "");
    toast_end = t_now + (b && *b ? 4.0 : 2.0);
    dirty_all = 1;
}

/* give the sound its targets */
static void apply(void)
{
    for (int i = 0; i < TONES; i++) {
        float eq = fminf(1.f, sqrtf(300.f / (float)TONE_HZ[i]));     /* the high ones are piercing: a little softer */
        snd_tone(i, lit(i) ? powf((float)S.lv[i] / 100.f, 1.5f) * eq : 0.f);
        snd_breathe(i, breathe[i]);
    }
    snd_volume((float)S.vol / 100.f);
    snd_beat((float)S.beat2 * .5f);
    snd_room((float)S.room / 100.f);
    snd_voice(S.voice);
    snd_octave(S.oct);
    snd_slow(S.move > 0);
}
static void changed(void) { apply(); save_at = t_now + 5; dirty_all = 1; }

static void arm_timer(void) { timer_end = TIMER[timer] ? t_now + TIMER[timer] * 60.0 : 0; }

static void move_step(void)
{
    for (int i = 0; i < TONES; i++) breathe[i] = S.move ? rnd(.15f, 1) : 1;
    if (S.move == 2 && playing) {
        int i = pick(TONES);
        if (lit(i)) { if (S.n_on > 2) unlight(i); }
        else { light_tone(i); if (S.n_on > 4) unlight(S.on[0]); }
    }
    next_move = t_now + rnd(4, 9);
    apply();
}

static void start(void)
{
    if (!S.n_on) light_tone(4);
    playing = 1;
    move_step();
    snd_play(1, 1.2f);
    if (timer && timer_end == 0) arm_timer();
    dirty_all = 1;
}
static void stop(float secs)
{
    playing = 0; timer = 0; timer_end = 0;
    snd_play(0, secs);
    dirty_all = 1;
}

/* the blends before X or Y replaced them: holding X goes back */
#define BACKS 16
static struct { int on[TONES], n_on, lv[TONES], beat2, room, oct, sel, preset; } back[BACKS];
static int n_back;
static void keep_blend(void)
{
    if (n_back == BACKS) memmove(back, back + 1, sizeof(back[0]) * (size_t)--n_back);
    memcpy(back[n_back].on, S.on, sizeof(S.on)); memcpy(back[n_back].lv, S.lv, sizeof(S.lv));
    back[n_back].n_on = S.n_on; back[n_back].beat2 = S.beat2; back[n_back].room = S.room;
    back[n_back].oct = S.oct; back[n_back].sel = S.sel; back[n_back].preset = S.preset;
    n_back++;
}
static void go_back(void)
{
    if (!n_back) { toast("Nothing to go back to yet", NULL); return; }
    n_back--;
    memcpy(S.on, back[n_back].on, sizeof(S.on)); memcpy(S.lv, back[n_back].lv, sizeof(S.lv));
    S.n_on = back[n_back].n_on; S.beat2 = back[n_back].beat2; S.room = back[n_back].room;
    S.oct = back[n_back].oct; S.sel = back[n_back].sel; S.preset = back[n_back].preset;
    start(); changed();
    toast("Back to the one before", NULL);
}

static void surprise(void)
{
    keep_blend();
    int order[TONES], n = 2 + pick(3);
    for (int i = 0; i < TONES; i++) order[i] = i;
    for (int i = TONES - 1; i > 0; i--) { int k = pick(i + 1), t = order[i]; order[i] = order[k]; order[k] = t; }
    S.n_on = 0;
    for (int i = 0; i < n; i++) light_tone(order[i]);
    for (int i = 0; i < TONES; i++) S.lv[i] = (int)roundf(rnd(30, 90));
    S.beat2 = rnd(0, 1) < .4f ? 0 : (int)roundf(rnd(1, 16));
    S.room = (int)roundf(rnd(10, 80));
    S.oct = pick(3);
    char s[96] = ""; int k = 0;
    for (int i = 0; i < TONES; i++) if (lit(i)) {
        char h[16]; hz_text(h, sizeof(h), i);
        size_t at = strlen(s);
        snprintf(s + at, sizeof(s) - at, "%s%s", k++ ? ", " : "", h);
        if (k == 1) S.sel = i;
    }
    strncat(s, " Hz", sizeof(s) - strlen(s) - 1);
    start(); changed();
    toast("Chance chose", s);
}

static void next_preset(void)
{
    keep_blend();
    S.preset = (S.preset + 1) % PRESETS;
    S.n_on = 0;
    for (int i = 0; i < PRESET[S.preset].n; i++) light_tone(PRESET[S.preset].t[i]);
    for (int i = 0; i < TONES; i++) S.lv[i] = 70;
    S.oct = 0;
    S.sel = PRESET[S.preset].t[0];
    start(); changed();
    toast(PRESET[S.preset].name, PRESET[S.preset].say);
}

/* the D-pad goes to whichever neighbouring pane lies that way on the screen */
void ui_pane_step(int *sel, int b)
{
    float dx = b == B_RIGHT ? 1 : b == B_LEFT ? -1 : 0, dy = b == B_DOWN ? 1 : b == B_UP ? -1 : 0;
    float a0 = (float)(*sel * 40 - 90) * .0174533f, best = .05f;
    int to = *sel;
    for (int s = 1; s >= -1; s -= 2) {
        int i = (*sel + s + TONES) % TONES;
        float a = (float)(i * 40 - 90) * .0174533f;
        float d = (cosf(a) - cosf(a0)) * dx + (sinf(a) - sinf(a0)) * dy;
        if (d > best + .001f) { best = d; to = i; }
    }
    *sel = to;
}

static void ear(int step)            /* -1 leaves */
{
    static const int PART[] = { EAR_QUIET, EAR_LEFT, EAR_RIGHT, EAR_BEAT };
    if (step > 3) step = -1;
    if (step < 0) { screen = WINDOW; snd_ear(EAR_OFF); S.tested = 1; save_at = t_now + 5; }
    else { screen = EAR; ear_step = step; snd_ear(PART[step]); }
    dirty_all = 1;
}

static void row_change(int d)
{
    int before;
    switch (row) {
    case R_VOLUME: S.vol = clampi(S.vol + d * 5, 0, 100); break;
    case R_BEAT:   S.beat2 = clampi(S.beat2 + d, 0, 24); break;
    case R_ROOM:   S.room = clampi(S.room + d * 5, 0, 100); break;
    case R_VOICE:  S.voice = clampi(S.voice + d, 0, 2); break;
    case R_OCTAVE: S.oct = clampi(S.oct + d, 0, 2); break;
    case R_MOVE:   before = S.move; S.move = clampi(S.move + d, 0, 2); if (S.move != before) move_step(); break;
    case R_TIMER:
        before = timer; timer = clampi(timer + d, 0, 3);
        if (timer != before) { if (playing) arm_timer(); else timer_end = 0; }
        break;
    case R_BLANK:  S.blank = clampi(S.blank + d, 0, 3); break;
    case R_EAR:    return;
    }
    changed();
}

static void act(int b, int again)    /* again: a held button repeating */
{
    if (b == B_L2 || b == B_R2) {
        S.vol = clampi(S.vol + (b == B_R2 ? 5 : -5), 0, 100);
        changed();
        char s[32]; snprintf(s, sizeof(s), "Volume %d%%", S.vol); toast(s, NULL);
        return;
    }
    if (screen == PANEL) {
        if (b == B_UP) { row = (row + ROWS - 1) % ROWS; dirty_all = 1; return; }
        if (b == B_DOWN) { row = (row + 1) % ROWS; dirty_all = 1; return; }
        if (b == B_LEFT || b == B_RIGHT) { row_change(b == B_RIGHT ? 1 : -1); return; }
    } else if (screen == WINDOW && b <= B_RIGHT) {
        ui_pane_step(&S.sel, b); save_at = t_now + 5; dirty_all = 1; return;
    }
    if (screen == WINDOW && (b == B_L1 || b == B_R1)) {
        S.lv[S.sel] = clampi(S.lv[S.sel] + (b == B_R1 ? 5 : -5), 0, 100);
        changed();
        return;
    }
    if (again) return;
    if (screen == EAR) {
        if (b == B_A) ear(ear_step + 1);
        else if (b == B_B || b == B_START) ear(-1);
        return;
    }
    switch (b) {
    case B_START: screen = screen == PANEL ? WINDOW : PANEL; toast_end = 0; dirty_all = 1; break;
    case B_B: if (playing) stop(1.2f); else start(); break;
    case B_Y: next_preset(); break;
    case B_A:
        if (screen == PANEL) { if (row == R_EAR) ear(0); break; }
        if (lit(S.sel)) unlight(S.sel);
        else { light_tone(S.sel); if (!playing) start(); }
        changed();
        break;
    }
}

static int repeats(int b) { return b <= B_RIGHT || (b >= B_L1 && b <= B_R2); }

void ui_press(int b, double now)
{
    if (b < 0 || b >= B_COUNT) return;
    t_now = now; last_press = now; held[b] = 1;
    if (light == LIGHT_OFF || peek_until > 0) {
        /* Screen off is also a pocket lock: only SELECT wakes it. Anything else just says so. */
        swallow[b] = 1;
        if (b == B_SELECT) { light = LIGHT_ON; peek_until = 0; toast_end = 0; }
        else if (peek_until <= 0) { light = LIGHT_ON; toast("Press SELECT to wake", "Buttons are locked while it's off."); peek_until = now + 2.5; }
        dirty_all = 1;
        return;
    }
    if (light == LIGHT_DIM) { light = LIGHT_ON; dirty_all = 1; }
    swallow[b] = 0;
    repeat_at[b] = now + (b == B_MENU ? 1.0 : b == B_X ? .6 : .4);
    if (b == B_SELECT) { light = LIGHT_OFF; return; }
    if (b == B_X) { x_down = screen != EAR; return; }      /* a tap or a hold? decided in release and tick */
    if (b == B_MENU) { toast("Keep holding to quit", NULL); return; }
    act(b, 0);
}
void ui_release(int b, double now)
{
    t_now = now;
    if (b < 0 || b >= B_COUNT) return;
    if (b == B_X && x_down && screen != EAR && light != LIGHT_OFF) surprise();
    if (b == B_X) x_down = 0;
    held[b] = swallow[b] = 0;
}

int ui_light(void) { return light; }
void ui_redraw(void) { dirty_all = 1; }

int ui_tick(double now)
{
    t_now = now;
    for (int b = 0; b < B_COUNT; b++) {
        if (!held[b] || swallow[b]) continue;
        if (b == B_MENU) { if (now >= repeat_at[b]) return 1; continue; }
        if (b == B_X && x_down && screen != EAR && now >= repeat_at[b]) { x_down = 0; go_back(); }
        if (repeats(b) && now >= repeat_at[b]) { repeat_at[b] = now + .09; last_press = now; act(b, 1); }
    }
    if (playing && now >= next_move && S.move) move_step();
    if (playing && timer_end > 0 && now >= timer_end) stop(45);
    if (save_at > 0 && now >= save_at) { save_at = 0; ui_save(); }
    if (peek_until > 0 && now >= peek_until) { peek_until = 0; light = LIGHT_OFF; }
    if (screen == EAR && now - last_press > 300) ear(-1);  /* left on its test tone: go back to the window */
    int mins = BLANK[S.blank];
    if (peek_until <= 0 && mins && screen != EAR && light != LIGHT_OFF) {
        double idle = now - last_press;
        if (idle > mins * 60) light = LIGHT_OFF;
        else if (idle > mins * 30) light = LIGHT_DIM;
    }
    return 0;
}

/* ---------- drawing ---------- */

static const UiEnv *E;
static float glass[TONES], shine[TONES], shown_glass[TONES], shown_shine[TONES];
static int settled[TONES];
static double last_draw, next_pane;   /* breathing panes are redrawn at most 12 times a second */
static char status_was[200];

static void note_text(char *out, size_t n, double f)
{
    static const char *N[] = { "C", "C" SHARP, "D", "D" SHARP, "E", "F", "F" SHARP, "G", "G" SHARP, "A", "A" SHARP, "B" };
    double m = 69 + 12 * (double)log2f((float)(f / 440)); int k = (int)lround(m), c = (int)lround((m - k) * 100);
    snprintf(out, n, "%s%d  %s%d cents", N[k % 12], k / 12 - 1, c < 0 ? MINUS : "+", abs(c));
}

/* top right: the battery and anything that is running */
static int status_lines(char out[4][40])
{
    int n = 0;
    if (!E->out_ok) snprintf(out[n++], 40, "No sound output");
    if (E->battery >= 0) snprintf(out[n++], 40, "%d%%%s", E->battery, E->charging ? " charging" : "");
    if (timer_end > 0) snprintf(out[n++], 40, "Fades in %d min", (int)ceil((timer_end - t_now) / 60));
    if (S.beat2 && n < 3) snprintf(out[n++], 40, "Beat %g Hz", S.beat2 * .5);
    return n;
}

static void draw_corners(void)
{
    char s[64], st[4][40];
    /* top left: what tradition says, fitted round the window's curve */
    text(SMALL, 22, 38, AT_LEFT, C_SOFT, .75f, "Tradition says");
    static const int room_for[3] = { 285, 245, 215 };
    const char *p = MEANING[S.sel];
    for (int l = 0; l < 3 && *p; l++) {
        size_t cut = 0;
        for (size_t k = 1; k <= strlen(p) && k < sizeof(s); k++) if (p[k] == ' ' || !p[k]) {
            memcpy(s, p, k); s[k] = 0;
            if (cut && text_w(SMALL, s) > room_for[l]) break;
            cut = k;
        }
        memcpy(s, p, cut); s[cut] = 0;
        text(SMALL, 22, 70 + l * 30, AT_LEFT, C_INK, 1, s);
        p += cut; while (*p == ' ') p++;
    }
    int n = status_lines(st);
    for (int i = 0; i < n; i++) text(SMALL, SCR_W - 22, 38 + i * 32, AT_RIGHT, i == 0 && !E->out_ok ? C_GOLD : C_SOFT, 1, st[i]);

    char h[16]; hz_text(h, sizeof(h), S.sel);
    snprintf(s, sizeof(s), "%s Hz", h);
    text(BIG, 20, 706, AT_LEFT, C_INK, 1, s);
    note_text(s, sizeof(s), hz(S.sel));
    text(SMALL, 22, 746, AT_LEFT, C_GOLD, 1, s);

    int on = lit(S.sel);
    snprintf(s, sizeof(s), "%d%%", S.lv[S.sel]);
    text(BODY, SCR_W - 22, 700, AT_RIGHT, on ? C_INK : C_SOFT, on ? 1 : .7f, s);
    text(SMALL, SCR_W - 30 - text_w(BODY, s), 700, AT_RIGHT, C_SOFT, 1, on ? "Level" : "Unlit");
    draw_round(SCR_W - 22 - 200, 726, 200, 12, 6, C_LINE, 1);
    if (S.lv[S.sel]) draw_round(SCR_W - 22 - 200, 726, 12 + 188 * S.lv[S.sel] / 100, 12, 6, PANE_COLOR[S.sel], on ? 1 : .5f);
}

static void draw_toast(void)
{
    int w1 = text_w(BODY, toast1), w2 = text_w(SMALL, toast2), w = (w1 > w2 ? w1 : w2) + 56, h = toast2[0] ? 92 : 58;
    int x = (SCR_W - w) / 2, y = SCR_H - 24 - h;
    draw_round(x - 2, y - 2, w + 4, h + 4, 14, C_STONE, 1);
    draw_round(x, y, w, h, 12, C_DEEP, 1);
    text(BODY, SCR_W / 2, y + 40, AT_CENTER, C_GOLD, 1, toast1);
    if (toast2[0]) text(SMALL, SCR_W / 2, y + 74, AT_CENTER, C_INK, 1, toast2);
}

static void draw_panel(void)
{
    enum { PW = 600, PH = 604, RH = 50 };
    int x = (SCR_W - PW) / 2, y = (SCR_H - PH) / 2;
    draw_round(x - 3, y - 3, PW + 6, PH + 6, 19, C_STONE, 1);
    draw_round(x, y, PW, PH, 16, C_DEEP, 1);
    text(TITLE, SCR_W / 2, y + 60, AT_CENTER, C_INK, 1, "Shape the blend");
    for (int r = 0; r < ROWS; r++) {
        char v[40] = ""; const char *name = ""; int can_l = 1, can_r = 1;
        switch (r) {
        case R_VOLUME: name = "Volume"; snprintf(v, sizeof(v), "%d%%", S.vol); can_l = S.vol > 0; can_r = S.vol < 100; break;
        case R_BEAT: name = "Headphone beat"; if (S.beat2) snprintf(v, sizeof(v), "%g Hz", S.beat2 * .5); else snprintf(v, sizeof(v), "Off"); can_l = S.beat2 > 0; can_r = S.beat2 < 24; break;
        case R_ROOM: name = "Room"; if (S.room) snprintf(v, sizeof(v), "%d%%", S.room); else snprintf(v, sizeof(v), "Off"); can_l = S.room > 0; can_r = S.room < 100; break;
        case R_VOICE: name = "Voice"; snprintf(v, sizeof(v), "%s", VOICE[S.voice]); can_l = S.voice > 0; can_r = S.voice < 2; break;
        case R_OCTAVE: name = "Octave"; snprintf(v, sizeof(v), "%s", OCTAVE[S.oct]); can_l = S.oct > 0; can_r = S.oct < 2; break;
        case R_MOVE: name = "Movement"; snprintf(v, sizeof(v), "%s", MOVE[S.move]); can_l = S.move > 0; can_r = S.move < 2; break;
        case R_TIMER: name = "Fade out after"; if (timer) snprintf(v, sizeof(v), "%d min", TIMER[timer]); else snprintf(v, sizeof(v), "Never"); can_l = timer > 0; can_r = timer < 3; break;
        case R_BLANK: name = "Screen off after"; if (BLANK[S.blank]) snprintf(v, sizeof(v), "%d min", BLANK[S.blank]); else snprintf(v, sizeof(v), "Never"); can_l = S.blank > 0; can_r = S.blank < 3; break;
        case R_EAR: name = "Left / right ear test"; break;
        }
        int by = y + 82 + r * RH, tb = by + 34;
        if (r == row) draw_round(x + 14, by, PW - 28, RH - 2, 8, 0x43202a, 1);
        text(BODY, x + 32, tb, AT_LEFT, r == row ? C_INK : C_SOFT, 1, name);
        if (r == R_EAR) { text(SMALL, x + PW - 34, tb, AT_RIGHT, C_GOLD, 1, r == row ? "press A" : ""); continue; }
        text(BODY, x + PW - 130, tb, AT_CENTER, C_GOLD, 1, v);
        if (r == row && can_l) draw_arrow(x + PW - 232, by + RH / 2 - 1, 14, -1, C_INK);
        if (r == row && can_r) draw_arrow(x + PW - 30, by + RH / 2 - 1, 14, 1, C_INK);
    }
    text(SMALL, SCR_W / 2, y + PH - 22, AT_CENTER, C_SOFT, 1, "START closes this.   Hold X: the blend before.");
}

static void draw_ear(void)
{
    static const char *HEAD[] = { "Ear test", "Left ear", "Right ear", "Both ears" };
    static const char *SAY[][3] = {
        { "Put your headphones on, then press A.", "It plays left, then right, then the headphone beat.", "" },
        { "The tone should be in your left ear only.", "If you hear it in both, the output is mono.", "" },
        { "Now only in your right ear.", "If left and right are swapped, turn your headphones round.", "" },
        { "Two tones, 4 Hz apart: a slow pulse in your head.", "Now take one side off. If the pulse stops, it is truly stereo.",
          "If one ear alone still pulses, left and right are being mixed." } };
    draw_fill(C_DEEP);
    text(TITLE, SCR_W / 2, 104, AT_CENTER, C_INK, 1, HEAD[ear_step]);
    int l = ear_step == 1 || ear_step == 3, r = ear_step == 2 || ear_step == 3;
    for (int side = 0; side < 2; side++) {
        int cx = side ? 692 : 332, on = side ? r : l; uint32_t c = side ? PANE_COLOR[5] : PANE_COLOR[2];
        if (on) for (int k = 5; k > 0; k--) draw_disc((float)cx, 290, 112 + (float)k * 9, c, .08f);
        draw_disc((float)cx, 290, 112, C_STONE, 1);
        draw_disc((float)cx, 290, 102, 0x241013, 1);
        draw_disc((float)cx, 290, 102, c, on ? 1 : .2f);
        text(BODY, cx, 302, AT_CENTER, on ? C_DEEP : C_SOFT, 1, side ? "Right" : "Left");
    }
    for (int i = 0; i < 3; i++) text(SMALL, SCR_W / 2, 486 + i * 38, AT_CENTER, i ? C_SOFT : C_INK, 1, SAY[ear_step][i]);
    char s[120];
    if (!E->out_ok) snprintf(s, sizeof(s), "There is no sound output open.");
    else if (E->channels == 1) snprintf(s, sizeof(s), "The %s opened this output in MONO.", E->out_label);
    else if (E->channels) snprintf(s, sizeof(s), "The %s opened this output with %d channels at %d Hz.", E->out_label, E->channels, E->rate);
    else snprintf(s, sizeof(s), "Playing through the %s.", E->out_label);
    text(SMALL, SCR_W / 2, 640, AT_CENTER, C_GOLD, 1, s);
    text(SMALL, SCR_W / 2, 712, AT_CENTER, C_SOFT, 1, ear_step < 3 ? "A next      B leave" : "A done");
}

int ui_draw(uint32_t *fb, double now, const UiEnv *env, Box *out)
{
    SndView v; int n = 0;
    float dt = (float)(now - last_draw);
    t_now = now; E = env;
    snd_view(&v);
    /* the glass follows the sound: Movement's breathing is the audio thread's own */
    float k = 1.f - expf(-(dt < 0 ? 0 : dt > 1 ? 1 : dt) / .25f);
    for (int i = 0; i < TONES; i++) {
        float lv = (float)S.lv[i] / 100.f * v.glow[i];
        float g = lit(i) ? (playing ? .55f + .45f * lv : .72f) : .2f, s = lit(i) && playing ? lv : 0.f;
        glass[i] += (g - glass[i]) * k; shine[i] += (s - shine[i]) * k;
        if (fabsf(g - glass[i]) < .004f) glass[i] = g;
        if (fabsf(s - shine[i]) < .004f) shine[i] = s;
        settled[i] = glass[i] == g && shine[i] == s;
    }
    last_draw = now;

    if (toast_end > 0 && now >= toast_end) { toast_end = 0; dirty_all = 1; }
    char sig[200] = "", st[4][40]; int m = status_lines(st);
    snprintf(sig, 24, "%d/%d/%d/", env->out_ok, env->channels, env->rate);
    for (int i = 0; i < m; i++) strncat(sig, st[i], sizeof(sig) - strlen(sig) - 1);
    if (strcmp(sig, status_was)) { strcpy(status_was, sig); dirty_all = 1; }

    if (dirty_all) out[n++] = (Box){ 0, 0, SCR_W, SCR_H };
    else if (screen != EAR && now >= next_pane) {
        next_pane = now + .08;
        for (int i = 0; i < TONES; i++)
            if (fabsf(glass[i] - shown_glass[i]) > .008f || fabsf(shine[i] - shown_shine[i]) > .012f ||
                (settled[i] && (glass[i] != shown_glass[i] || shine[i] != shown_shine[i]))) out[n++] = draw_pane_box(i);
    }
    for (int b = 0; b < n; b++) {
        draw_start(fb, out[b]);
        if (screen == EAR) { draw_ear(); if (toast_end > 0) draw_toast(); continue; }
        draw_window(glass, shine, S.sel, playing);
        draw_corners();
        if (screen == PANEL) draw_panel();
        if (toast_end > 0) draw_toast();
        for (int i = 0; i < TONES; i++) {
            Box p = draw_pane_box(i);
            if (dirty_all || (out[b].x == p.x && out[b].y == p.y)) { shown_glass[i] = glass[i]; shown_shine[i] = shine[i]; }
        }
    }
    dirty_all = 0;
    return n;
}

/* ---------- remembering ---------- */
void ui_save(void)
{
    FILE *f = fopen("state.txt.tmp", "w");
    if (!f) return;
    fprintf(f, "lit");
    for (int i = 0; i < S.n_on; i++) fprintf(f, " %d", S.on[i]);
    fprintf(f, "\nlevels");
    for (int i = 0; i < TONES; i++) fprintf(f, " %d", S.lv[i]);
    fprintf(f, "\nvolume %d\nbeat_halves %d\nroom %d\nvoice %d\noctave %d\nmovement %d\nscreen_off %d\npreset %d\nselected %d\near_tested %d\n",
            S.vol, S.beat2, S.room, S.voice, S.oct, S.move, S.blank, S.preset, S.sel, S.tested);
    int ok = fflush(f) == 0 && fsync(fileno(f)) == 0;
    if (fclose(f) == 0 && ok) rename("state.txt.tmp", "state.txt");   /* the old one stays until the new one is whole */
}

static void load(void)
{
    FILE *f = fopen("state.txt", "r");
    if (!f) return;
    char line[200];
    while (fgets(line, sizeof(line), f)) {
        char *p = strpbrk(line, " \r\n");
        if (!p) continue;
        if (*p == ' ') *p++ = 0; else *p = 0;
        if (!strcmp(line, "lit") || !strcmp(line, "levels")) {
            int tones = line[1] == 'i', k = 0; char *e;
            if (tones) S.n_on = 0;
            for (long v = strtol(p, &e, 10); e != p && k < TONES; p = e, v = strtol(p, &e, 10), k++) {
                if (tones) { if (v >= 0 && v < TONES) light_tone((int)v); }
                else S.lv[k] = v < 0 ? 0 : v > 100 ? 100 : (int)v;
            }
            continue;
        }
        static const struct { const char *k; int *v, top; } K[] = {
            { "volume", &S.vol, 100 }, { "beat_halves", &S.beat2, 24 }, { "room", &S.room, 100 }, { "voice", &S.voice, 2 },
            { "octave", &S.oct, 2 }, { "movement", &S.move, 2 }, { "screen_off", &S.blank, 3 }, { "preset", &S.preset, PRESETS - 1 },
            { "selected", &S.sel, TONES - 1 }, { "ear_tested", &S.tested, 1 } };
        for (size_t i = 0; i < sizeof(K) / sizeof(K[0]); i++) if (!strcmp(line, K[i].k)) {
            long v = strtol(p, NULL, 10);
            *K[i].v = v < 0 ? 0 : v > K[i].top ? K[i].top : (int)v;
        }
    }
    fclose(f);
}

void ui_init(unsigned seed)
{
    rng = seed ? seed : 1;
    for (int i = 0; i < 8; i++) rnd(0, 1);
    memset(&S, 0, sizeof(S));
    S.on[0] = 3; S.on[1] = 4; S.on[2] = 5; S.n_on = 3;     /* the web page's opening blend */
    for (int i = 0; i < TONES; i++) { S.lv[i] = 70; breathe[i] = 1; glass[i] = .2f; shine[i] = 0; }
    S.vol = 35; S.room = 25; S.blank = 1; S.preset = PRESETS - 1; S.sel = 4;
    load();
    screen = WINDOW; row = 0; playing = 0; timer = 0; timer_end = 0; light = LIGHT_ON; dirty_all = 1; last_press = 0; toast_end = 0; save_at = 0;
    peek_until = 0; next_pane = 0; n_back = 0; x_down = 0;
    memset(held, 0, sizeof(held));
    apply();
    if (!S.tested) ear(0);                                 /* the very first time: check the headphones */
}

void ui_peek(UiPeek *p)
{
    *p = (UiPeek){ playing, S.sel, 0, screen, timer, S.lv[S.sel], S.vol, S.beat2, S.voice, S.oct, S.move };
    for (int i = 0; i < S.n_on; i++) p->on |= 1 << S.on[i];
}
