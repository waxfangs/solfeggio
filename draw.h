/* SOLFEGGIO WINDOW - drawing: the rose window (the web page's own shapes) and the lettering.
 * Software drawing into one 1024x768 picture, only inside the clip box, so a small change is cheap. */
#ifndef SOL_DRAW_H
#define SOL_DRAW_H
#include <stdint.h>

#define SCR_W 1024
#define SCR_H 768

typedef struct { int x, y, w, h; } Box;

/* the web page's colours */
#define C_BG    0x2b1216
#define C_DEEP  0x1f0b0f
#define C_LINE  0x5d3338
#define C_INK   0xf6e9d6
#define C_SOFT  0xd3b8a6
#define C_STONE 0xcdb99c
#define C_GOLD  0xf0bd4a
extern const uint32_t PANE_COLOR[9];

enum { AT_LEFT, AT_CENTER, AT_RIGHT };
#define SHARP "\x01"
#define MINUS "\x02"

void draw_init(void);                              /* works out the window once */
void draw_start(uint32_t *fb, Box clip);
void draw_fill(uint32_t c);
/* glass: how solid each pane's colour is (0..1); light: how strongly it shines; sel: -1 for none */
void draw_window(const float *glass, const float *light, int sel, int playing);
Box  draw_pane_box(int i);
void draw_round(int x, int y, int w, int h, int r, uint32_t c, float a);
void draw_disc(float cx, float cy, float r, uint32_t c, float a);
void draw_arrow(int cx, int cy, int size, int dir, uint32_t c);   /* dir -1 left, 1 right */
int  text_w(int font, const char *s);
void text(int font, int x, int base, int align, uint32_t c, float a, const char *s);

/* the fonts, in the order font.h has them */
enum { SMALL, BODY, BIG, PANE, PANE_EDGE, TITLE };

#endif
