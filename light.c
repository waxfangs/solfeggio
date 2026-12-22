/* SOLFEGGIO WINDOW - the backlight (see light.h) */
#include <stdio.h>
#include <fcntl.h>
#include <glob.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include "light.h"
#include "ui.h"
#include "log.h"

#ifndef BACKLIGHTS
#define BACKLIGHTS "/sys/class/backlight/*/brightness"      /* (tests point this at a pretend one) */
#endif
#define NOTE ".light-was"
#define LCD_SET 0x102                /* Allwinner's display driver, as STITCH uses it: 0..255 */
#define LCD_GET 0x103

static char path[200];               /* a standard Linux backlight, if there is one */
static int was = -1, now_at = LIGHT_ON;

static int disp(unsigned long cmd, int v)
{
    int fd = open("/dev/disp", O_RDWR | O_CLOEXEC);
    if (fd < 0) return -1;
    unsigned long p[4] = { 0, (unsigned long)v, 0, 0 };
    int r = ioctl(fd, cmd, p);
    close(fd);
    return r;
}
static int num_read(const char *f) { int n = -1; FILE *h = fopen(f, "r"); if (h) { if (fscanf(h, "%d", &n) != 1) n = -1; fclose(h); } return n; }
static void num_write(const char *f, int n) { FILE *h = fopen(f, "w"); if (h) { fprintf(h, "%d\n", n); fclose(h); } }

static void find(void)
{
    glob_t g;
    if (glob(BACKLIGHTS, 0, NULL, &g) == 0 && g.gl_pathc > 0) snprintf(path, sizeof(path), "%s", g.gl_pathv[0]);
    globfree(&g);
}
static int get(void) { return path[0] ? num_read(path) : disp(LCD_GET, 0); }
static void set(int v) { if (path[0]) num_write(path, v); else disp(LCD_SET, v); }

void light_start(void)
{
    find();
    light_back();                    /* left over from a run that didn't finish */
    nlog("backlight: %s, at %d", path[0] ? path : "/dev/disp", get());
}

void light_set(int level)
{
    if (level == now_at) return;
    if (level == LIGHT_ON) { light_back(); return; }
    if (now_at == LIGHT_ON) {        /* read it fresh: it may have been changed since */
        was = get();
        if (was > 0) num_write(NOTE, was);
    }
    now_at = level;
    if (was <= 0) return;            /* couldn't tell how bright it is, so leave it; the picture goes black anyway */
    int dim = was / 4 > 0 ? was / 4 : 1;
    set(level == LIGHT_OFF ? 0 : dim);
}

void light_back(void)
{
    if (!path[0]) find();
    int v = was > 0 ? was : num_read(NOTE);
    if (v > 0) set(v);
    unlink(NOTE);
    was = -1; now_at = LIGHT_ON;
}
