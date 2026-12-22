/* SOLFEGGIO WINDOW on a pretend Brick: the real app (main.c and all) runs on this stand-in for SDL.
 * Time is simulated. A script presses the buttons and listens to what comes out of each ear.
 *   ./brick 1 shots   first time ever: ear test, every button, screen off, an adapter coming and going
 *   ./brick 2 shots   opened again: is the last blend still there?
 *   ./brick 3 shots   button mashing (built with the memory checkers by `make mash`)
 *   ./brick 4 shots   six hours of Chance with the screen off, then the fade-out timer */
#undef main
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <unistd.h>
#include <semaphore.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/resource.h>
#include "SDL.h"
#include "../ui.h"
#include "../sound.h"

int solfeggio_main(int argc, char **argv);
#define ROOT "/tmp/solfeggio-brick"
static int run_no, fails, passes;
static char shots[512];
#define CHECK(c, ...) do { int ok_ = (c); if (ok_) passes++; else fails++; printf("  %s ", ok_ ? "ok  " : "FAIL"); printf(__VA_ARGS__); printf("\n"); fflush(stdout); } while (0)

/* ---------- time, and the script that runs alongside the app ---------- */
static double now_s;
static sem_t to_app, to_script;
static double script_wake; static int script_done;
static void wait_s(double s) { script_wake = now_s + s; sem_post(&to_app); sem_wait(&to_script); }

/* ---------- the pretend sound card ---------- */
static SDL_AudioSpec spec; static int dev_id, dev_on, opens;
static char dev_name[96];
static double owed;
#define KEEP (48000 * 4)
static float ear_l[KEEP], ear_r[KEEP]; static long heard;
static float peak_out; static long bad, bad_step;
static void pump(double s)
{
    static float buf[8192 * 2];
    if (!dev_on) return;
    owed += s * spec.freq;
    while (dev_on && owed >= spec.samples) {
        spec.callback(spec.userdata, (Uint8 *)buf, spec.samples * 8);
        for (int i = 0; i < spec.samples; i++) {
            float l = buf[2 * i], r = buf[2 * i + 1];
            if (!isfinite(l) || !isfinite(r)) bad++;
            if (fabsf(l) > peak_out) peak_out = fabsf(l);
            if (fabsf(r) > peak_out) peak_out = fabsf(r);
            float last = ear_l[(heard + KEEP - 1) % KEEP];
            if (heard && fabsf(l - last) > .5f) bad_step++;
            ear_l[heard % KEEP] = l; ear_r[heard % KEEP] = r; heard++;
        }
        owed -= spec.samples;
    }
}
static void loud(double secs, float *l, float *r)     /* rms of each ear over the last secs */
{
    long n = (long)(secs * 48000); double a = 0, b = 0;
    for (long i = heard - n; i < heard; i++) { a += ear_l[i % KEEP] * (double)ear_l[i % KEEP]; b += ear_r[i % KEEP] * (double)ear_r[i % KEEP]; }
    *l = (float)sqrt(a / (double)n); *r = (float)sqrt(b / (double)n);
}
static double tone(const float *x, double f)          /* strength of f over the last 2 seconds */
{
    double re = 0, im = 0, ws = 0; long n = 96000;
    for (long i = 0; i < n; i++) { double w = .5 - .5 * cos(2 * M_PI * i / n), a = 2 * M_PI * f * i / 48000; double v = x[(heard - n + i) % KEEP] * w; re += v * cos(a); im += v * sin(a); ws += w; }
    return 2 * sqrt(re * re + im * im) / ws;
}

/* ---------- the pretend system: sound cards and a backlight, as files ---------- */
static void put_file(const char *p, const char *t) { FILE *f = fopen(p, "w"); if (f) { fputs(t, f); fclose(f); } }
static int light_now(void) { int v = -1; FILE *f = fopen(ROOT "/light/lcd/brightness", "r"); if (f) { if (fscanf(f, "%d", &v) != 1) v = -1; fclose(f); } return v; }
static void adapter(int in)
{
    const char *brick = " 0 [audiocodec     ]: audiocodec - audiocodec\n                      audiocodec\n";
    char t[400]; snprintf(t, sizeof(t), "%s%s", brick, in ? " 1 [Device         ]: USB-Audio - USB Audio Device\n                      Generic USB Audio\n" : "");
    put_file(ROOT "/asound/cards", t);
    if (in) { if (system("mkdir -p " ROOT "/asound/card1/pcm0p/sub0 && ln -sfn card1 " ROOT "/asound/Device")) exit(2); put_file(ROOT "/asound/card1/pcm0p/sub0/hw_params", "access: RW\nchannels: 2\nrate: 48000 (48000/1)\n"); }
    else if (system("rm -rf " ROOT "/asound/card1 " ROOT "/asound/Device")) exit(2);
}
static void new_world(void)
{
    if (system("rm -rf " ROOT " && mkdir -p " ROOT "/app " ROOT "/light/lcd " ROOT "/asound/card0/pcm0p/sub0 && ln -s card0 " ROOT "/asound/audiocodec")) exit(2);
    put_file(ROOT "/asound/card0/pcm0p/sub0/hw_params", "access: RW\nchannels: 2\nrate: 48000 (48000/1)\n");
    put_file(ROOT "/light/lcd/brightness", "120\n");
    adapter(0);
}

/* ---------- SDL ---------- */
static SDL_Event queue[256]; static int qn;
static void push(SDL_Event e) { if (qn < 256) queue[qn++] = e; }
static uint32_t tex[SCR_W * SCR_H]; static long uploads, upload_px, presents, blacks; static int cleared, copied;
static int rects_bad;
int SDL_Init(Uint32 f) { (void)f; return 0; }
void SDL_Quit(void) {}
const char *SDL_GetError(void) { return "pretend"; }
Uint64 SDL_GetPerformanceFrequency(void) { return 1000000; }
Uint64 SDL_GetPerformanceCounter(void) { return (Uint64)(now_s * 1e6) + 1; }
void SDL_Delay(Uint32 ms)
{
    now_s += ms / 1000.0; pump(ms / 1000.0);
    if (!script_done && now_s >= script_wake) { sem_post(&to_script); sem_wait(&to_app); }
}
SDL_Window *SDL_CreateWindow(const char *t, int x, int y, int w, int h, Uint32 f) { (void)t; (void)x; (void)y; (void)w; (void)h; (void)f; return (SDL_Window *)1; }
int SDL_ShowCursor(int s) { return s; }
SDL_Renderer *SDL_CreateRenderer(SDL_Window *w, int i, Uint32 f) { (void)w; (void)i; (void)f; return (SDL_Renderer *)1; }
int SDL_SetHint(const char *a, const char *b) { (void)a; (void)b; return 1; }
SDL_Texture *SDL_CreateTexture(SDL_Renderer *r, Uint32 a, int b, int c, int d) { (void)r; (void)a; (void)b; (void)c; (void)d; return (SDL_Texture *)1; }
void SDL_DestroyTexture(SDL_Texture *t) { (void)t; }
int SDL_UpdateTexture(SDL_Texture *t, const SDL_Rect *r, const void *p, int pitch)
{
    (void)t;
    if (r->x < 0 || r->y < 0 || r->w <= 0 || r->h <= 0 || r->x + r->w > SCR_W || r->y + r->h > SCR_H) { rects_bad++; return -1; }
    for (int y = 0; y < r->h; y++) memcpy(tex + (r->y + y) * SCR_W + r->x, (const char *)p + y * pitch, (size_t)r->w * 4);
    uploads++; upload_px += r->w * r->h;
    return 0;
}
int SDL_GetRendererOutputSize(SDL_Renderer *r, int *w, int *h) { (void)r; *w = SCR_W; *h = SCR_H; return 0; }
int SDL_SetRenderDrawColor(SDL_Renderer *r, Uint8 a, Uint8 b, Uint8 c, Uint8 d) { (void)r; (void)a; (void)b; (void)c; (void)d; return 0; }
int SDL_RenderClear(SDL_Renderer *r) { (void)r; cleared = 1; copied = 0; return 0; }
int SDL_RenderCopy(SDL_Renderer *r, SDL_Texture *t, const SDL_Rect *a, const SDL_Rect *b) { (void)r; (void)t; (void)a; (void)b; copied = 1; return 0; }
void SDL_RenderPresent(SDL_Renderer *r) { (void)r; presents++; if (!copied) blacks++; }
int SDL_PollEvent(SDL_Event *e) { if (!qn) return 0; *e = queue[0]; memmove(queue, queue + 1, (size_t)--qn * sizeof(*queue)); return 1; }
int SDL_NumJoysticks(void) { return 1; }
int SDL_IsGameController(int i) { (void)i; return 1; }
SDL_GameController *SDL_GameControllerOpen(int i) { (void)i; return (SDL_GameController *)1; }
void SDL_GameControllerClose(SDL_GameController *g) { (void)g; }
SDL_Joystick *SDL_JoystickOpen(int i) { (void)i; return (SDL_Joystick *)1; }
void SDL_JoystickClose(SDL_Joystick *j) { (void)j; }
const char *SDL_GetCurrentAudioDriver(void) { return "alsa"; }
SDL_AudioDeviceID SDL_OpenAudioDevice(const char *n, int cap, const SDL_AudioSpec *w, SDL_AudioSpec *h, int ch)
{
    (void)n; (void)ch;
    if (cap) { fails++; printf("  FAIL it opened an input\n"); return 0; }
    const char *a = getenv("AUDIODEV");
    if (a && strstr(a, "Device") && access(ROOT "/asound/card1", F_OK)) return 0;
    snprintf(dev_name, sizeof(dev_name), "%s", a ? a : "default");
    spec = *w; *h = *w; opens++; owed = 0;
    return (SDL_AudioDeviceID)(dev_id = 1 + opens);
}
void SDL_CloseAudioDevice(SDL_AudioDeviceID d) { if ((int)d == dev_id) dev_on = 0; }
void SDL_PauseAudioDevice(SDL_AudioDeviceID d, int p) { if ((int)d == dev_id) dev_on = !p; }

/* ---------- pressing buttons, as the Brick's own pad does ---------- */
static const int SDLB[B_COUNT] = { SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_DOWN, SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
    SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_Y, SDL_CONTROLLER_BUTTON_X,    /* Nintendo labels */
    SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, -1, -2, SDL_CONTROLLER_BUTTON_START, SDL_CONTROLLER_BUTTON_BACK, SDL_CONTROLLER_BUTTON_GUIDE };
static void button(int b, int down)
{
    SDL_Event e; memset(&e, 0, sizeof(e));
    if (SDLB[b] < 0) { e.caxis.type = SDL_CONTROLLERAXISMOTION; e.caxis.axis = SDLB[b] == -1 ? SDL_CONTROLLER_AXIS_TRIGGERLEFT : SDL_CONTROLLER_AXIS_TRIGGERRIGHT; e.caxis.value = down ? 32000 : 0; }
    else { e.cbutton.type = down ? SDL_CONTROLLERBUTTONDOWN : SDL_CONTROLLERBUTTONUP; e.cbutton.button = (Uint8)SDLB[b]; }
    push(e);
}
static void hold(int b, double s) { button(b, 1); wait_s(s); button(b, 0); wait_s(.1); }
static void tap(int b) { hold(b, .08); }

static void shot(const char *name)
{
    char p[700]; snprintf(p, sizeof(p), "%s/%s.ppm", shots, name);
    FILE *f = fopen(p, "wb"); if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", SCR_W, SCR_H);
    for (int i = 0; i < SCR_W * SCR_H; i++) { fputc((int)(tex[i] >> 16) & 255, f); fputc((int)(tex[i] >> 8) & 255, f); fputc((int)tex[i] & 255, f); }
    fclose(f);
}
static UiPeek peek(void) { UiPeek p; ui_peek(&p); return p; }
static void quit(void) { if (ui_light() == LIGHT_OFF) tap(B_SELECT); button(B_MENU, 1); wait_s(3); fails++; printf("  FAIL still running after holding MENU\n"); exit(1); }
static void to_pane(int want)      /* the shortest way round is found by trying the four directions */
{
    for (int n = 0; n < 12 && peek().sel != want; n++) {
        int from = peek().sel, dir = (want - from + 9) % 9 <= 4 ? 1 : 8, next = (from + dir) % 9;
        for (int b = B_UP; b <= B_RIGHT; b++) { int s = from; ui_pane_step(&s, b); if (s == next) { tap(b); break; } }
    }
}
static void to_row(int r) { for (int i = 0; i < r; i++) tap(B_DOWN); }

/* ---------- the scripts ---------- */
static void script_first(void)
{
    float l, r;
    wait_s(1.5);
    printf("the first time: the ear test\n");
    CHECK(peek().screen == 2, "it opens on the ear test"); shot("1-ear-start");
    loud(.5, &l, &r); CHECK(l == 0 && r == 0, "and waits quietly");
    tap(B_A); wait_s(1.5); shot("2-ear-left"); loud(.5, &l, &r); CHECK(l > .02f && r == 0, "A: left only (left %.3f, right %.3f)", l, r);
    tap(B_A); wait_s(1.5); loud(.5, &l, &r); CHECK(r > .02f && l == 0, "A: right only (left %.3f, right %.3f)", l, r);
    tap(B_A); wait_s(4); shot("3-ear-both"); CHECK(tone(ear_l, 396) > .03 && tone(ear_r, 400) > .03 && tone(ear_l, 400) < .001 && tone(ear_r, 396) < .001, "A: 396 Hz left, 400 Hz right, neither in the other");
    tap(B_A); wait_s(1); CHECK(peek().screen == 0, "A: to the window"); shot("4-window-stopped");
    loud(.5, &l, &r); CHECK(l == 0 && r == 0, "nothing plays until asked");

    printf("the window\n");
    tap(B_B); wait_s(5); shot("5-middle-trio");
    CHECK(peek().playing && tone(ear_l, 417) > .005 && tone(ear_l, 528) > .005 && tone(ear_l, 639) > .005 && tone(ear_l, 285) < .001, "B starts the opening blend: 417, 528, 639");
    int seen = 0; for (int i = 0; i < 9; i++) { to_pane(i); if (peek().sel == i) seen |= 1 << i; }
    CHECK(seen == 511, "the D-pad reaches all nine panes");
    static const int HZ[9] = { 174, 285, 396, 417, 528, 639, 741, 852, 963 }; int good = 0;
    for (int i = 0; i < 9; i++) {
        to_pane(i); int was = peek().on >> i & 1;
        if (was) { tap(B_A); wait_s(4); }
        double off = tone(ear_l, HZ[i]); tap(B_A); wait_s(4);
        double on = tone(ear_l, HZ[i]); good += on > .004 && off < on * .02;
        if (!was) { tap(B_A); wait_s(4); }
    }
    CHECK(good == 9, "A lights and unlights each one, and the right pitch is heard (%d of 9)", good);
    to_pane(4); int lv = peek().level; tap(B_R1); tap(B_R1); CHECK(peek().level == lv + 10, "R raises the level"); hold(B_L1, 2.5); CHECK(peek().level == 0, "holding L takes it all the way down"); hold(B_R1, 3);
    CHECK(peek().level == 100, "holding R takes it all the way up"); shot("6-level");
    hold(B_R2, .8); CHECK(peek().volume > 40, "R2 raises the volume (%d%%)", peek().volume); hold(B_L2, 1.2);
    static const int WANT[6] = { 7, 56, 448, 252, 16, 12 }; good = 0;
    for (int i = 0; i < 6; i++) { tap(B_Y); good += peek().on == WANT[i]; if (i == 3) { wait_s(1.5); shot("7-original-six"); wait_s(4); to_pane(0); wait_s(1); shot("7b-original-six"); } wait_s(.5); }
    CHECK(good == 6, "Y goes through the six presets in order");
    int kinds = 0, last = 0; for (int i = 0; i < 12; i++) { tap(B_X); int n = __builtin_popcount((unsigned)peek().on); if (n < 2 || n > 4) kinds = -99; if (peek().on != last) kinds++; last = peek().on; if (i == 11) { wait_s(1); shot("8-surprise"); } wait_s(1); }
    CHECK(kinds >= 9, "X: a surprise of 2 to 4 tones each time");

    { UiPeek a = peek(); tap(B_X); tap(B_X); tap(B_Y); hold(B_X, .9); hold(B_X, .9); hold(B_X, .9); UiPeek b = peek();
      CHECK(a.on == b.on && a.sel == b.sel && a.level == b.level && a.octave == b.octave && a.beat2 == b.beat2, "holding X goes back, one blend at a time"); }

    printf("the panel\n");
    tap(B_Y); tap(B_START); CHECK(peek().screen == 1, "START opens it");
    to_row(1); hold(B_LEFT, 3); CHECK(peek().beat2 == 0, "beat off"); for (int i = 0; i < 8; i++) tap(B_RIGHT);
    CHECK(peek().beat2 == 8, "beat to 4 Hz"); to_row(1); hold(B_LEFT, 3); wait_s(6); shot("9-panel");
    CHECK(tone(ear_l, 174) > .003 && tone(ear_r, 178) > .003 && tone(ear_r, 174) < .001, "174 left, 178 right");
    to_row(1); tap(B_RIGHT); tap(B_RIGHT); CHECK(peek().voice == 2, "voice to Organ");
    to_row(1); tap(B_RIGHT); CHECK(peek().octave == 1, "octave 1 down"); wait_s(4); CHECK(tone(ear_l, 87) > .003, "87 Hz is heard");
    to_row(1); tap(B_RIGHT); CHECK(peek().move == 1, "movement to Drift");
    to_row(1); tap(B_RIGHT); CHECK(peek().timer == 1, "timer to 10 minutes");
    tap(B_START); wait_s(3); shot("10-octave-timer"); CHECK(peek().screen == 0, "START closes it");

    printf("the screen going off\n");
    long u = uploads; float before, x; loud(1, &before, &x);
    wait_s(65); CHECK(light_now() == 30, "a minute untouched: dimmed (120 to %d)", light_now());
    wait_s(62); CHECK(light_now() == 0, "two minutes: off"); CHECK(uploads > u, "it had been drawing the drift until then");
    u = uploads; long pr = presents; wait_s(30); loud(1, &l, &r); CHECK(l > .001f && uploads == u && presents == pr, "still playing, and drawing nothing at all");
    int on0 = peek().on; tap(B_B); tap(B_A); tap(B_X); tap(B_Y); CHECK(light_now() == 120 && peek().playing && peek().on == on0, "in a pocket: other buttons only show a note, and change nothing"); shot("11-pocket");
    wait_s(3); CHECK(light_now() == 0, "and it goes dark again by itself");
    tap(B_SELECT); wait_s(.2); CHECK(light_now() == 120 && peek().playing, "SELECT wakes it: light back to 120, still playing");
    tap(B_SELECT); CHECK(light_now() == 0, "SELECT turns it off at once"); tap(B_SELECT); wait_s(.3);
    CHECK(light_now() == 120, "and on again");

    printf("an adapter coming and going\n");
    CHECK(strstr(dev_name, "audiocodec") != NULL, "playing through the Brick (%s)", dev_name);
    adapter(1); wait_s(5); CHECK(strstr(dev_name, "Device") != NULL && dev_on, "plugged in: moved to it (%s)", dev_name);
    adapter(0); { SDL_Event e; memset(&e, 0, sizeof(e)); e.adevice.type = SDL_AUDIODEVICEREMOVED; e.adevice.which = (Uint32)dev_id; dev_on = 0; push(e); }
    wait_s(3); loud(1, &l, &r); CHECK(strstr(dev_name, "audiocodec") != NULL && dev_on && l > .001f, "pulled out: back on the Brick, still playing");

    printf("the timer\n");
    double t0 = now_s; while (peek().playing && now_s < t0 + 600) wait_s(1); CHECK(!peek().playing && now_s > t0 + 300, "after 10 minutes it begins to fade"); wait_s(20); loud(1, &l, &r); float mid = l; wait_s(40); loud(1, &l, &r);
    CHECK(mid > 0 && l == 0, "slowly, to silence");

    printf("leaving\n");
    CHECK(light_now() == 0, "and the screen has gone off by itself"); tap(B_SELECT);
    hold(B_L2, .05); tap(B_Y); tap(B_Y); tap(B_B); wait_s(1);
    UiPeek p = peek(); FILE *f = fopen(ROOT "/expect", "w"); if (f) { fprintf(f, "%d %d %d %d %d %d %d", p.on, p.sel, p.volume, p.beat2, p.voice, p.octave, p.move); fclose(f); }
    quit();
}
static void script_again(void)
{
    wait_s(1.5);
    UiPeek p = peek(), q = { 0 }; FILE *f = fopen(ROOT "/expect", "r");
    int n = f ? fscanf(f, "%d %d %d %d %d %d %d", &q.on, &q.sel, &q.volume, &q.beat2, &q.voice, &q.octave, &q.move) : 0; if (f) fclose(f);
    CHECK(n == 7 && p.on == q.on && p.sel == q.sel && p.volume == q.volume && p.beat2 == q.beat2 && p.voice == q.voice && p.octave == q.octave && p.move == q.move, "the last blend came back exactly");
    CHECK(p.screen == 0 && !p.playing, "straight to the window, quiet until asked");
    tap(B_B); wait_s(3); float l, r; loud(1, &l, &r); CHECK(l > .001f, "B plays it");
    quit();
}
static void script_mash(void)
{
    static int down[B_COUNT];
    const char *s = getenv("SEED"); srand(s ? (unsigned)atoi(s) : 11);
    wait_s(1);
    double end = now_s + 600;
    while (now_s < end) {
        int b = rand() % (B_COUNT - 1);          /* everything but MENU */
        if (b == B_SELECT && rand() % 3) b = B_A;
        down[b] = !down[b]; button(b, down[b]);
        if (rand() % 400 == 0) adapter(rand() % 2);
        wait_s(rand() % 250 ? .02 + rand() % 12 * .01 : 5 + rand() % 140);
    }
    for (int b = 0; b < B_COUNT; b++) if (down[b]) button(b, 0);
    wait_s(4); if (ui_light() == LIGHT_OFF) tap(B_SELECT);
    wait_s(1); if (peek().screen == 2) tap(B_B);
    CHECK(1, "ten minutes of random presses");
    quit();
}
static long rss_kb(void) { long pages = 0, x; FILE *f = fopen("/proc/self/statm", "r"); if (f) { if (fscanf(f, "%ld %ld", &x, &pages) != 2) pages = 0; fclose(f); } return pages * 4; }
static void script_long(void)
{
    wait_s(1); tap(B_B); tap(B_Y); tap(B_START); to_row(5); tap(B_RIGHT); tap(B_RIGHT); tap(B_START); wait_s(300);
    CHECK(peek().move == 2 && light_now() == 0, "Chance, playing, screen off");
    long u = uploads, m0 = rss_kb(); int blends = 0, last = 0, few = 9, many = 0, quiet = 0;
    for (int i = 0; i < 6 * 60; i++) {
        wait_s(60); int on = peek().on, n = __builtin_popcount((unsigned)on); blends += on != last; last = on;
        if (n < few) few = n;
        if (n > many) many = n;
        float l, r; loud(1, &l, &r); quiet += l < 1e-4f || r < 1e-4f;
    }
    long m1 = rss_kb();
    CHECK(quiet == 0, "six hours: it never went silent"); CHECK(blends > 200 && few >= 2 && many <= 4, "Chance kept moving (%d changes a minute apart, %d to %d tones)", blends, few, many);
    CHECK(uploads == u, "nothing was drawn"); CHECK(m1 - m0 < 64, "memory didn't grow (%ld kB, then %ld kB)", m0, m1);
    struct stat st; CHECK(stat("solfeggio-log.txt", &st) == 0 && st.st_size < 20000, "the log stayed small (%ld bytes)", (long)st.st_size);
    quit();
}
static void *script(void *u)
{
    (void)u; sem_wait(&to_script);
    run_no == 1 ? script_first() : run_no == 2 ? script_again() : run_no == 3 ? script_mash() : script_long();
    return NULL;
}

int main(int argc, char **argv)
{
    run_no = argc > 1 ? atoi(argv[1]) : 1;
    char cwd[256]; if (!getcwd(cwd, sizeof(cwd))) return 2;
    snprintf(shots, sizeof(shots), "%s/%s", cwd, argc > 2 ? argv[2] : "shots"); mkdir(shots, 0755);
    if (run_no != 2) new_world();
    if (chdir(ROOT "/app")) return 2;
    if (run_no == 4) put_file("state.txt", "ear_tested 1\nlevels 70 nonsense\nvolume 9999\nselected -4\nlit 3 3 99 4\n\xff\xfe\n");   /* a damaged file must not matter */
    printf("---- run %d\n", run_no); fflush(stdout);
    sem_init(&to_app, 0, 0); sem_init(&to_script, 0, 0);
    pthread_t t; pthread_create(&t, NULL, script, NULL);
    char *av[] = { "solfeggio", NULL };
    int code = solfeggio_main(1, av);
    printf("afterwards\n");
    float l, r; loud(.02, &l, &r);
    CHECK(code == 0 && !dev_on, "it closed the sound card and ended cleanly"); CHECK(l == 0 && r == 0, "the last thing heard was silence, not a cut");
    CHECK(light_now() == 120 && access(".light-was", F_OK) != 0, "the screen's brightness is as it was found");
    CHECK(bad == 0 && peak_out < .95f && bad_step == 0, "all sound was sane; loudest sample %.2f", peak_out);
    CHECK(rects_bad == 0, "nothing was drawn off the edge");
    printf("run %d: %d ok, %d failed\n", run_no, passes, fails);
    fflush(stdout); _exit(fails != 0);
}
