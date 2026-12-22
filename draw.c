/* SOLFEGGIO WINDOW - drawing (see draw.h) */
#include <math.h>
#include <string.h>
#include "draw.h"
#include "font.h"

const uint32_t PANE_COLOR[9] = { 0xc8322f, 0xe0702a, 0xe5b02f, 0x6a9f3f, 0x1f9a83, 0x3f9fd8, 0x3a5fd0, 0x8450bd, 0xd2588f };

/* The page's window is 400 units across, its outer circle 198 in radius. */
#define U 1.88f                      /* pixels per unit: fills the screen's height */
#define CX (SCR_W / 2)
#define CY (SCR_H / 2)
#define DEG (3.14159265f / 180.f)

static uint32_t base[SCR_W * SCR_H]; /* everything behind the glass */
#define PB 300                       /* a pane, its lead and its light, in a box this big */
static int8_t edge[9][PB * PB];      /* distance to the pane's edge in quarter pixels, minus = inside */
static int pane_x[9], pane_y[9];     /* the box's corner */
static int medal_x[9], medal_y[9];   /* the pale circle the number sits in */
#define MB 126
static uint8_t medal_fill[MB * MB], medal_line[MB * MB];

static uint32_t *px;
static int cx0, cy0, cx1, cy1;       /* clip */

static inline float clamp1(float v) { return v < 0.f ? 0.f : v > 1.f ? 1.f : v; }
static inline uint32_t mix(uint32_t d, uint32_t s, unsigned a)   /* a 0..256 */
{
    uint32_t rb = d & 0xff00ff, g = d & 0x00ff00;
    rb += (((s & 0xff00ff) - rb) * a) >> 8;
    g += (((s & 0x00ff00) - g) * a) >> 8;
    return 0xff000000u | (rb & 0xff00ff) | (g & 0x00ff00);
}
static inline void put(int x, int y, uint32_t c, float a)
{
    if (x < cx0 || x >= cx1 || y < cy0 || y >= cy1 || a <= 0.f) return;
    uint32_t *p = &px[y * SCR_W + x];
    *p = mix(*p, c, (unsigned)(clamp1(a) * 256.f + .5f));
}

void draw_start(uint32_t *fb, Box c)
{
    px = fb;
    cx0 = c.x < 0 ? 0 : c.x; cy0 = c.y < 0 ? 0 : c.y;
    cx1 = c.x + c.w > SCR_W ? SCR_W : c.x + c.w; cy1 = c.y + c.h > SCR_H ? SCR_H : c.y + c.h;
}

void draw_fill(uint32_t c)
{
    for (int y = cy0; y < cy1; y++) for (int x = cx0; x < cx1; x++) px[y * SCR_W + x] = 0xff000000u | c;
}

void draw_disc(float cx, float cy, float r, uint32_t c, float a)
{
    int y0 = (int)(cy - r - 1), y1 = (int)(cy + r + 2), x0 = (int)(cx - r - 1), x1 = (int)(cx + r + 2);
    if (y0 < cy0) y0 = cy0;
    if (y1 > cy1) y1 = cy1;
    if (x0 < cx0) x0 = cx0;
    if (x1 > cx1) x1 = cx1;
    for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
        float dx = (float)x + .5f - cx, dy = (float)y + .5f - cy;
        put(x, y, c, a * clamp1(r + .5f - sqrtf(dx * dx + dy * dy)));
    }
}

void draw_round(int x, int y, int w, int h, int r, uint32_t c, float a)
{
    for (int j = y < cy0 ? cy0 : y; j < y + h && j < cy1; j++)
        for (int i = x < cx0 ? cx0 : x; i < x + w && i < cx1; i++) {
            float fx = (float)i + .5f, fy = (float)j + .5f, cov = 1.f;
            float qx = fx < (float)(x + r) ? (float)(x + r) - fx : fx > (float)(x + w - r) ? fx - (float)(x + w - r) : 0.f;
            float qy = fy < (float)(y + r) ? (float)(y + r) - fy : fy > (float)(y + h - r) ? fy - (float)(y + h - r) : 0.f;
            if (qx > 0.f && qy > 0.f) cov = clamp1((float)r + .5f - sqrtf(qx * qx + qy * qy));
            put(i, j, c, a * cov);
        }
}

void draw_arrow(int cx, int cy, int size, int dir, uint32_t c)
{
    for (int k = 0; k <= size; k++) {        /* column by column from the tip */
        float half = (float)k * .75f;
        for (int y = -(int)half - 1; y <= (int)half + 1; y++)
            put(cx + dir * (size / 2 - k), cy + y, c, clamp1(half + .5f - fabsf((float)y)));
    }
}

/* ---------- the window ---------- */

/* distance to a pane's edge, in units; u runs outward along the pane, v across it. Minus inside.
 * Two straight sides, a half circle at the outer end, and the centre's circle at the inner end. */
static float pane_dist(float u, float v)
{
    v = fabsf(v);
    const float ax = 56.f * cosf(15 * DEG), ay = 56.f * sinf(15 * DEG);
    const float bx = 134.f * cosf(18 * DEG), by = 134.f * sinf(18 * DEG);
    float dx = bx - ax, dy = by - ay, t = clamp1(((u - ax) * dx + (v - ay) * dy) / (dx * dx + dy * dy));
    float d = hypotf(u - ax - dx * t, v - ay - dy * t);              /* the straight side */
    float r = hypotf(u, v);
    if (u >= bx) d = fminf(d, fabsf(hypotf(u - bx, v) - by));        /* the outer end */
    if (atan2f(v, u) <= 15 * DEG) d = fminf(d, fabsf(r - 56.f));     /* the inner end */
    int in = u >= bx ? hypotf(u - bx, v) < by : r > 56.f && u > 0 && v < ay + (u - ax) * dy / dx;
    return in ? -d : d;
}

void draw_init(void)
{
    draw_start(base, (Box){ 0, 0, SCR_W, SCR_H });
    draw_fill(C_BG);
    draw_disc(CX, CY, 198 * U, 0xcdb99c, 1);
    draw_disc(CX, CY, 189 * U, 0x8d7762, 1);
    draw_disc(CX, CY, 185 * U, 0xbda88b, 1);
    for (int i = 0; i < 9; i++) {
        float a = (float)(i * 40 - 90) * DEG, ca = cosf(a), sa = sinf(a);
        /* the small round jewel after this pane */
        float ja = (float)(i * 40 - 70) * DEG, jx = CX + 170 * U * cosf(ja), jy = CY + 170 * U * sinf(ja);
        draw_disc(jx, jy, 10.5f * U, 0x4a3329, 1);
        draw_disc(jx, jy, 7.5f * U, PANE_COLOR[i], 1);
        pane_x[i] = (int)(CX + 112 * U * ca) - PB / 2;
        pane_y[i] = (int)(CY + 112 * U * sa) - PB / 2;
        medal_x[i] = (int)lroundf(CX + 134 * U * ca) - MB / 2;
        medal_y[i] = (int)lroundf(CY + 134 * U * sa) - MB / 2;
        for (int y = 0; y < PB; y++) for (int x = 0; x < PB; x++) {
            float fx = ((float)(pane_x[i] + x) + .5f - CX) / U, fy = ((float)(pane_y[i] + y) + .5f - CY) / U;
            float d = pane_dist(fx * ca + fy * sa, fy * ca - fx * sa) * U;
            float q = roundf(d * 4.f);
            edge[i][y * PB + x] = (int8_t)(q < -127.f ? -127.f : q > 127.f ? 127.f : q);
            put(pane_x[i] + x, pane_y[i] + y, 0x241013, clamp1(.5f - d));
            put(pane_x[i] + x, pane_y[i] + y, 0x4a3329, clamp1(2.5f * U + .5f - fabsf(d)));
        }
    }
    draw_disc(CX, CY, 48 * U, 0x8d7762, 1);
    draw_disc(CX, CY, 44 * U, 0x4a3329, 1);
    draw_disc(CX, CY, 40 * U, C_GOLD, 1);
    for (int y = 0; y < MB; y++) for (int x = 0; x < MB; x++) {
        float d = hypotf((float)x + .5f - MB / 2.f, (float)y + .5f - MB / 2.f) - 31 * U;
        medal_fill[y * MB + x] = (uint8_t)(clamp1(.5f - d) * 255);
        medal_line[y * MB + x] = (uint8_t)(clamp1(1.25f * U + .5f - fabsf(d)) * 255);
    }
}

Box draw_pane_box(int i) { return (Box){ pane_x[i], pane_y[i], PB, PB }; }

/* the part of a w x h box at x, y that is inside the clip */
static int within(int x, int y, int w, int h, int *x0, int *y0, int *x1, int *y1)
{
    *x0 = x < cx0 ? cx0 - x : 0; *y0 = y < cy0 ? cy0 - y : 0;
    *x1 = x + w > cx1 ? cx1 - x : w; *y1 = y + h > cy1 ? cy1 - y : h;
    return *x0 < *x1 && *y0 < *y1;
}

void draw_window(const float *glass, const float *light, int sel, int playing)
{
    int x0, y0, x1, y1;
    for (int y = cy0; y < cy1; y++) memcpy(px + y * SCR_W + cx0, base + y * SCR_W + cx0, (size_t)(cx1 - cx0) * 4);

    for (int i = 0; i < 9; i++) {            /* light spilling onto the stone round a lit pane */
        if (light[i] <= .01f || !within(pane_x[i], pane_y[i], PB, PB, &x0, &y0, &x1, &y1)) continue;
        uint16_t lut[128];
        for (int q = 0; q < 128; q++) { float d = (float)q / 127.f; lut[q] = (uint16_t)(150.f * light[i] * (1 - d) * (1 - d)); }
        for (int y = y0; y < y1; y++) {
            uint32_t *row = px + (pane_y[i] + y) * SCR_W + pane_x[i];
            const int8_t *e = edge[i] + y * PB;
            for (int x = x0; x < x1; x++) if (e[x] > 0 && lut[e[x]]) row[x] = mix(row[x], PANE_COLOR[i], lut[e[x]]);
        }
    }
    for (int i = 0; i < 9; i++) {
        if (!within(pane_x[i], pane_y[i], PB, PB, &x0, &y0, &x1, &y1)) continue;
        uint16_t a[256]; uint32_t c[256]; uint16_t ring[256], rim[256];
        for (int q = -128; q < 128; q++) {   /* by distance: how solid, what colour, the gold edge */
            float d = (float)q / 4.f;
            a[q + 128] = (uint16_t)(256.f * glass[i] * clamp1(.5f - d));
            c[q + 128] = mix(PANE_COLOR[i], 0xfff4dc, (unsigned)(38.f * light[i] * clamp1(-d / 32.f)));
            ring[q + 128] = i == sel ? (uint16_t)(256.f * clamp1(3 * U + .5f - fabsf(d))) : 0;
            rim[q + 128] = i == sel ? (uint16_t)(256.f * clamp1(4.6f * U + .5f - fabsf(d))) : 0;   /* a dark line either side, so gold shows on gold */
        }
        for (int y = y0; y < y1; y++) {
            uint32_t *row = px + (pane_y[i] + y) * SCR_W + pane_x[i];
            const int8_t *e = edge[i] + y * PB;
            for (int x = x0; x < x1; x++) {
                int q = e[x] + 128;
                if (a[q]) row[x] = mix(row[x], c[q], a[q]);
                if (rim[q]) row[x] = mix(row[x], C_BG, rim[q]);
                if (ring[q]) row[x] = mix(row[x], C_GOLD, ring[q]);
            }
        }
        if (within(medal_x[i], medal_y[i], MB, MB, &x0, &y0, &x1, &y1))
            for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
                uint32_t *p = &px[(medal_y[i] + y) * SCR_W + medal_x[i] + x];
                int f = medal_fill[y * MB + x], l = medal_line[y * MB + x];
                if (f) *p = mix(*p, 0xffffff, (unsigned)(f * 41) >> 8);
                if (l) *p = mix(*p, 0x2a1512, (unsigned)l + (l >> 7));
            }
        static const char *N[9] = { "174", "285", "396", "417", "528", "639", "741", "852", "963" };
        int tx = medal_x[i] + MB / 2, ty = medal_y[i] + MB / 2 + (int)(7 * U);
        text(PANE_EDGE, tx, ty, AT_CENTER, 0x1f0b0f, 1, N[i]);
        text(PANE, tx, ty, AT_CENTER, 0xffffff, 1, N[i]);
    }
    /* the centre: what B will do */
    for (int y = (int)(CY - 22 * U); y <= CY + 22 * U; y++) for (int x = (int)(CX - 16 * U); x <= CX + 18 * U; x++) {
        float ux = ((float)x + .5f - CX) / U, uy = ((float)y + .5f - CY) / U, d;
        if (playing) d = fmaxf(fabsf(ux) - 14, fabsf(uy) - 16);
        else d = fmaxf(-11 - ux, (fabsf(uy) * 28 + (ux + 11) * 21 - 28 * 21) / 35.f);
        put(x, y, C_BG, clamp1(.5f - d * U));
    }
}

/* ---------- lettering ---------- */
static const Glyph *glyph(int font, unsigned char ch)
{
    for (int g = FONT[font].first; g < FONT[font].first + FONT[font].count; g++) if (GLYPH[g].code == ch) return &GLYPH[g];
    return NULL;
}

int text_w(int font, const char *s)
{
    float w = 0;
    for (; *s; s++) { const Glyph *g = glyph(font, (unsigned char)*s); if (g) w += g->adv; }
    return (int)(w + .5f);
}

void text(int font, int x, int y, int align, uint32_t c, float a, const char *s)
{
    float at = (float)x;
    if (align) at -= (float)text_w(font, s) * (align == AT_CENTER ? .5f : 1.f);
    for (; *s; s++) {
        const Glyph *g = glyph(font, (unsigned char)*s);
        if (!g) continue;
        int gx = (int)floorf(at + .5f) + g->x, gy = y + g->y;
        if (gx < cx1 && gx + g->w > cx0 && gy < cy1 && gy + g->h > cy0) {
            const uint8_t *d = FONT_DATA + g->at;
            for (int j = 0; j < g->h; j++) for (int i = 0; i < g->w; i++) {
                int k = j * g->w + i, v = k & 1 ? d[k >> 1] & 15 : d[k >> 1] >> 4;
                if (v) put(gx + i, gy + j, c, a * (float)v / 15.f);
            }
        }
        at += g->adv;
    }
}
