/* SOLFEGGIO WINDOW - the screen and what the buttons do (no SDL in here, so a PC can run it) */
#ifndef SOL_UI_H
#define SOL_UI_H
#include <stdint.h>
#include "draw.h"

enum { B_UP, B_DOWN, B_LEFT, B_RIGHT, B_A, B_B, B_X, B_Y,
       B_L1, B_R1, B_L2, B_R2, B_START, B_SELECT, B_MENU, B_COUNT };

typedef struct {
    int battery, charging;           /* percent or -1 */
    int out_ok;
    const char *out_label;           /* "Brick" or "adapter" */
    int channels, rate;              /* what the hardware is really running at; 0 = couldn't tell */
} UiEnv;

void ui_init(unsigned seed);         /* reads state.txt; draw_init and snd_init come first */
void ui_press(int b, double now);
void ui_release(int b, double now);
int  ui_tick(double now);            /* returns 1 when it is time to quit */
enum { LIGHT_OFF, LIGHT_DIM, LIGHT_ON };
int  ui_light(void);                 /* what the screen's light should be */
/* redraws only what changed; fills boxes with the parts to send to the screen */
#define UI_BOXES 16
int  ui_draw(uint32_t *fb, double now, const UiEnv *env, Box *boxes);
void ui_redraw(void);                /* everything, next time */
void ui_save(void);

/* for tests */
typedef struct { int playing, sel, on, screen, timer, level, volume, beat2, voice, octave, move; } UiPeek;
void ui_peek(UiPeek *p);
void ui_pane_step(int *sel, int button);

#endif
