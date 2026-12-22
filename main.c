/* SOLFEGGIO WINDOW - for the TrimUI Brick Pro.
 * A stained-glass rose window; each of its nine panes is an exact tone. The pad code is DWELL's. */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include "audio.h"
#include "sound.h"
#include "ui.h"
#include "draw.h"
#include "battery.h"
#include "light.h"
#include "log.h"

#define VERSION "1.0.1"

static volatile int running = 1;
static void on_signal(int s) { (void)s; running = 0; }

/* ---------- settings (controls.cfg) ---------- */
static AudioConfig acfg = { 48000, 2048, "auto" };
static char audio_driver[32] = "auto";
static int nintendo_labels = 1;
static int raw_btn[B_COUNT] = { -1, -1, -1, -1, 1, 0, 3, 2, 4, 5, -1, -1, 7, 6, 8 };
static int raw_l2_axis = 2, raw_r2_axis = 5;

static void trim_ws(char *s)
{
    char *e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
}

static void load_config(void)
{
    FILE *f = fopen("controls.cfg", "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        if (line[0] == '#') continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        char *k = line, *v = eq + 1;
        trim_ws(k); while (*v == ' ') v++; trim_ws(v);
        if (!strcmp(k, "buffer")) acfg.frames = atoi(v);
        else if (!strcmp(k, "sample_rate")) acfg.rate = atoi(v);
        else if (!strcmp(k, "output_device")) snprintf(acfg.out, sizeof(acfg.out), "%s", v);
        else if (!strcmp(k, "audio_driver")) snprintf(audio_driver, sizeof(audio_driver), "%s", v);
        else if (!strcmp(k, "labels")) nintendo_labels = strcmp(v, "xbox") != 0;
        else if (!strcmp(k, "raw_l2_axis")) raw_l2_axis = atoi(v);
        else if (!strcmp(k, "raw_r2_axis")) raw_r2_axis = atoi(v);
        else {
            static const char *RN[B_COUNT] = { "raw_up", "raw_down", "raw_left", "raw_right", "raw_a", "raw_b", "raw_x", "raw_y",
                                               "raw_l1", "raw_r1", "raw_l2", "raw_r2", "raw_start", "raw_select", "raw_menu" };
            for (int b = 0; b < B_COUNT; b++) if (!strcmp(k, RN[b])) raw_btn[b] = atoi(v);
        }
    }
    fclose(f);
}

static double clock_now(void)
{
    static Uint64 p0;
    if (!p0) p0 = SDL_GetPerformanceCounter();
    return (double)(SDL_GetPerformanceCounter() - p0) / (double)SDL_GetPerformanceFrequency();
}

/* ---------- the pad: SDL's mapping, a learned pad.cfg (from another app), or raw buttons ---------- */
enum { SRC_NONE, SRC_BTN, SRC_HAT, SRC_AXIS };
typedef struct { int type, idx, val, base; } Src;
enum { P_LX = B_COUNT, P_LY, P_RX, P_RY, P_R3, P_L3, P_COUNT };
static const char *PNAME[P_COUNT] = { "up","down","left","right","a","b","x","y","l1","r1","l2","r2",
                                      "start","select","menu","lx","ly","rx","ry","r3","l3" };
static Src pmap[P_COUNT];
static int pad_learned;
static int held[B_COUNT];

static void press(int b) { if (b >= 0 && b < B_COUNT) { held[b] = 1; ui_press(b, clock_now()); } }
static void release(int b) { if (b >= 0 && b < B_COUNT) { held[b] = 0; ui_release(b, clock_now()); } }

static void load_pad(void)
{
    FILE *f = fopen("pad.cfg", "r");
    if (!f) return;
    char line[128];
    int n = 0;
    while (fgets(line, sizeof(line), f)) {
        char name[16], type[8];
        int idx, val, base = 0;
        if (line[0] == '#' || sscanf(line, "%15s %7s %d %d %d", name, type, &idx, &val, &base) < 4) continue;
        for (int p = 0; p < P_COUNT; p++) {
            if (strcmp(name, PNAME[p])) continue;
            pmap[p].type = !strcmp(type, "btn") ? SRC_BTN : !strcmp(type, "hat") ? SRC_HAT : !strcmp(type, "axis") ? SRC_AXIS : SRC_NONE;
            pmap[p].idx = idx; pmap[p].val = val; pmap[p].base = base;
            n++;
        }
    }
    fclose(f);
    pad_learned = n > 0;
    nlog("pad.cfg: %d controls", n);
}

static int swap_label(int b)
{
    if (!nintendo_labels) return b;
    switch (b) { case B_A: return B_B; case B_B: return B_A; case B_X: return B_Y; case B_Y: return B_X; }
    return b;
}
static int pad_btn(int sdl_b)
{
    switch (sdl_b) {
    case SDL_CONTROLLER_BUTTON_DPAD_UP: return B_UP;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return B_DOWN;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return B_LEFT;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return B_RIGHT;
    case SDL_CONTROLLER_BUTTON_A: return swap_label(B_A);
    case SDL_CONTROLLER_BUTTON_B: return swap_label(B_B);
    case SDL_CONTROLLER_BUTTON_X: return swap_label(B_X);
    case SDL_CONTROLLER_BUTTON_Y: return swap_label(B_Y);
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return B_L1;
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return B_R1;
    case SDL_CONTROLLER_BUTTON_START: return B_START;
    case SDL_CONTROLLER_BUTTON_BACK: return B_SELECT;
    case SDL_CONTROLLER_BUTTON_GUIDE: return B_MENU;
    }
    return -1;
}
static void trigger(int b, int value)
{
    if (value > 16000 && !held[b]) press(b);
    else if (value < 8000 && held[b]) release(b);
}
static void pad_raw_event(const SDL_Event *e)
{
    for (int p = 0; p < B_COUNT; p++) {
        const Src *m = &pmap[p];
        if (e->type == SDL_JOYBUTTONDOWN || e->type == SDL_JOYBUTTONUP) {
            if (m->type != SRC_BTN || m->idx != e->jbutton.button) continue;
            if (e->type == SDL_JOYBUTTONDOWN) press(p); else release(p);
        } else if (e->type == SDL_JOYHATMOTION) {
            if (m->type != SRC_HAT || m->idx != e->jhat.hat) continue;
            int on = (e->jhat.value & m->val) != 0;
            if (on && !held[p]) press(p);
            else if (!on && held[p]) release(p);
        } else if (e->type == SDL_JOYAXISMOTION) {
            if (m->type != SRC_AXIS || m->idx != e->jaxis.axis) continue;
            float v = (float)(e->jaxis.value - m->base) * (float)m->val / 32767.f;
            if (v > 0.5f && !held[p]) press(p);
            else if (v < 0.25f && held[p]) release(p);
        }
    }
}
static void raw_fallback_event(const SDL_Event *e)
{
    if (e->type == SDL_JOYBUTTONDOWN || e->type == SDL_JOYBUTTONUP) {
        for (int b = 0; b < B_COUNT; b++) if (raw_btn[b] == e->jbutton.button) {
            if (e->type == SDL_JOYBUTTONDOWN) press(b); else release(b);
        }
    } else if (e->type == SDL_JOYHATMOTION) {
        static const int HB[4] = { B_UP, B_RIGHT, B_DOWN, B_LEFT };
        static const int HM[4] = { SDL_HAT_UP, SDL_HAT_RIGHT, SDL_HAT_DOWN, SDL_HAT_LEFT };
        for (int k = 0; k < 4; k++) {
            int on = (e->jhat.value & HM[k]) != 0;
            if (on && !held[HB[k]]) press(HB[k]);
            else if (!on && held[HB[k]]) release(HB[k]);
        }
    } else if (e->type == SDL_JOYAXISMOTION) {
        if (e->jaxis.axis == raw_l2_axis) trigger(B_L2, e->jaxis.value);
        if (e->jaxis.axis == raw_r2_axis) trigger(B_R2, e->jaxis.value);
    }
}

/* ---------- the screen ---------- */
static SDL_Renderer *g_ren;
static SDL_Texture *g_tex;
static uint32_t *g_fb;

static void show(int black)
{
    SDL_SetRenderDrawColor(g_ren, 0, 0, 0, 255);
    SDL_RenderClear(g_ren);
    if (!black) {
        int w = SCR_W, h = SCR_H; SDL_GetRendererOutputSize(g_ren, &w, &h);
        SDL_Rect dst;
        if (w * 3 > h * 4) { dst.h = h; dst.w = h * 4 / 3; } else { dst.w = w; dst.h = w * 3 / 4; }
        dst.x = (w - dst.w) / 2; dst.y = (h - dst.h) / 2;
        SDL_RenderCopy(g_ren, g_tex, NULL, &dst);
    }
    SDL_RenderPresent(g_ren);
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "--light-back")) { light_back(); return 0; }   /* launch.sh, after a crash */
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    signal(SIGHUP, on_signal);
    setvbuf(stdout, NULL, _IOLBF, 0);
    nlog_open("solfeggio-log.txt");
    nlog("SOLFEGGIO WINDOW %s", VERSION);
    load_config();
    if (strcmp(audio_driver, "auto") != 0) setenv("SDL_AUDIODRIVER", audio_driver, 1);
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK) != 0) {
        nlog("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }
    clock_now();
    SDL_Window *win = SDL_CreateWindow("SOLFEGGIO WINDOW", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, SCR_W, SCR_H, SDL_WINDOW_FULLSCREEN_DESKTOP);
    if (!win) win = SDL_CreateWindow("SOLFEGGIO WINDOW", 0, 0, SCR_W, SCR_H, 0);
    if (!win) { nlog("window failed: %s", SDL_GetError()); SDL_Quit(); return 1; }
    SDL_ShowCursor(SDL_DISABLE);
    g_ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!g_ren) g_ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    if (!g_ren) { nlog("renderer failed: %s", SDL_GetError()); SDL_Quit(); return 1; }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");      /* only matters if the screen isn't 1024x768 */
    g_tex = SDL_CreateTexture(g_ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, SCR_W, SCR_H);
    g_fb = malloc(SCR_W * SCR_H * 4);
    if (!g_tex || !g_fb) { nlog("screen buffer failed"); SDL_Quit(); return 1; }
    int sw = 0, sh = 0; SDL_GetRendererOutputSize(g_ren, &sw, &sh);
    nlog("screen: %d x %d", sw, sh);
    draw_init();

    load_pad();
    SDL_GameController *pad = NULL;
    SDL_Joystick *joy = NULL;
    for (int i = 0; i < SDL_NumJoysticks(); i++) {
        if (!pad_learned && SDL_IsGameController(i)) { pad = SDL_GameControllerOpen(i); if (pad) break; }
        if (!joy) joy = SDL_JoystickOpen(i);
    }
    nlog("pad: %s", pad ? "SDL mapping" : pad_learned ? "pad.cfg" : joy ? "raw buttons from controls.cfg" : "none found");

    light_start();
    if (acfg.rate < 8000 || acfg.rate > 192000) acfg.rate = 48000;
    snd_init(acfg.rate);
    ui_init((unsigned)time(NULL));
    audio_start(&acfg);

    int bat = -1, chg = 0, lit = LIGHT_ON;
    double next_bat = 0, next_show = 0, next_note = 60;
    while (running) {
        double now = clock_now();
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            switch (e.type) {
            case SDL_QUIT: running = 0; break;
            case SDL_CONTROLLERBUTTONDOWN: { int b = pad_btn(e.cbutton.button); if (b >= 0) press(b); } break;
            case SDL_CONTROLLERBUTTONUP: { int b = pad_btn(e.cbutton.button); if (b >= 0) release(b); } break;
            case SDL_CONTROLLERAXISMOTION:
                if (e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT) trigger(B_L2, e.caxis.value);
                else if (e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) trigger(B_R2, e.caxis.value);
                break;
            case SDL_JOYBUTTONDOWN: case SDL_JOYBUTTONUP: case SDL_JOYHATMOTION: case SDL_JOYAXISMOTION:
                if (pad) break;
                if (pad_learned) pad_raw_event(&e); else raw_fallback_event(&e);
                break;
            case SDL_JOYDEVICEADDED: if (!pad && !joy) joy = SDL_JoystickOpen(e.jdevice.which); break;
            case SDL_AUDIODEVICEREMOVED: if (!e.adevice.iscapture) audio_removed(e.adevice.which); break;
            }
        }
        if (ui_tick(now)) running = 0;
        audio_poll(now);

        int want = ui_light();
        if (want != lit) {
            if (want == LIGHT_OFF) show(1);              /* black first, then the light goes out */
            light_set(want);
            if (lit == LIGHT_OFF) { ui_redraw(); next_show = 0; }
            lit = want;
        }
        AudioStatus as;
        audio_status(&as);
        if (lit != LIGHT_OFF) {
            if (now >= next_bat) { battery_read(&bat, &chg); next_bat = now + 30; }
            UiEnv env = { bat, chg, as.ok, as.label, as.channels, as.rate };
            Box box[UI_BOXES];
            int n = ui_draw(g_fb, now, &env, box);
            for (int i = 0; i < n; i++) {
                SDL_Rect r = { box[i].x, box[i].y, box[i].w, box[i].h };
                if (r.x < 0) { r.w += r.x; r.x = 0; }
                if (r.y < 0) { r.h += r.y; r.y = 0; }
                if (r.x + r.w > SCR_W) r.w = SCR_W - r.x;
                if (r.y + r.h > SCR_H) r.h = SCR_H - r.y;
                SDL_UpdateTexture(g_tex, &r, g_fb + r.y * SCR_W + r.x, SCR_W * 4);
            }
            if (n || now >= next_show) { show(0); next_show = now + 2; }
        }
        if (now >= next_note) {                          /* a line every ten minutes, for when something needs fixing */
            SndView v; snd_view(&v);
            nlog("%.0f min: playing %s, sound uses %.1f%%, loudest %.2f, near the top %u, rescues %u", now / 60,
                 v.silent ? "no" : "yes", as.load * 100, v.peak, v.near_top, v.rescues);
            next_note = now + 600;
        }
        SDL_Delay(lit == LIGHT_OFF ? 60 : lit == LIGHT_DIM ? 80 : 33);   /* most of the time, asleep */
    }

    nlog("leaving");
    light_set(LIGHT_ON);
    ui_save();
    alarm(8);                                            /* if the sound card won't let go, end anyway; launch.sh tidies up */
    snd_ear(EAR_OFF);
    snd_play(0, .3f);
    SDL_Delay((Uint32)(350 + 3000 * acfg.frames / acfg.rate));           /* let the fade be heard */
    audio_stop();
    if (pad) SDL_GameControllerClose(pad);
    if (joy) SDL_JoystickClose(joy);
    SDL_DestroyTexture(g_tex);
    free(g_fb);
    SDL_Quit();
    nlog("bye");
    nlog_close();
    return 0;
}
