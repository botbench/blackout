/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Xander Soldaat (electric tapioca) */
/* Blackout: the settings page.
 *
 *   blackout --self-test          check fonts, pictures and drawing; needs no screen
 *   blackout --render FILE.ppm    write the page to a picture; needs no screen
 *   blackout --wake               turn the backlight on if it is off
 *   blackout --refresh            if Blackout is on, put the newest start-up script there (install.sh)
 *   blackout --uninstall          remove everything outside this folder (uninstall.sh)
 *   blackout --seconds N          run; end without saving after N seconds without a touch
 *
 * launch.sh stops MPC before this program and systemd starts MPC after it.
 *
 * MPC Live III hardware:
 *   screen  /dev/dri/card0, 800 x 1280 portrait. Our page is 1280 x 800, turned when it is copied.
 *   touch   "ILI210x Touchscreen", raw 0..2047 on both axes, turned the same way.
 */
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "stb_truetype.h"
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_NO_GIF
#include "stb_image.h"
#pragma GCC diagnostic pop

#define W 1280
#define H 800
#include "config.h"

#define BACKLIGHT "/sys/class/backlight/backlight-0/brightness"

static uint32_t page[H][W];                 /* 0xRRGGBB */
static volatile sig_atomic_t stopping;
static void on_signal(int s) { (void)s; stopping = 1; }

static double now_s(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

/* ---- drawing ---- */

typedef struct { unsigned char *data; stbtt_fontinfo info; } Font;
static Font regular, semibold;

static uint32_t mix(uint32_t a, uint32_t b, int alpha)   /* alpha 0..255: how much of b */
{
    uint32_t out = 0;
    for (int s = 0; s <= 16; s += 8) {
        int ca = (int)(a >> s & 255), cb = (int)(b >> s & 255);
        out |= (uint32_t)(ca + (cb - ca) * alpha / 255) << s;
    }
    return out;
}

static void fill(uint32_t c)
{
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) page[y][x] = c;
}

/* Rounded box with a smooth edge. A circle is a box with r = w / 2. */
static void box(int x0, int y0, int w, int h, float r, uint32_t c)
{
    float cx = (float)x0 + (float)w / 2, cy = (float)y0 + (float)h / 2;
    for (int y = y0 < 0 ? 0 : y0; y < y0 + h && y < H; y++)
        for (int x = x0 < 0 ? 0 : x0; x < x0 + w && x < W; x++) {
            float dx = fabsf((float)x + 0.5f - cx) - ((float)w / 2 - r);
            float dy = fabsf((float)y + 0.5f - cy) - ((float)h / 2 - r);
            float ox = dx > 0 ? dx : 0, oy = dy > 0 ? dy : 0;
            float cover = r - sqrtf(ox * ox + oy * oy) + 0.5f;
            if (cover <= 0) continue;
            page[y][x] = mix(page[y][x], c, cover >= 1 ? 255 : (int)(cover * 255));
        }
}

static int load_font(Font *f, const char *dir, const char *name)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *in = fopen(path, "rb");
    if (!in) { fprintf(stderr, "font %s: %s\n", path, strerror(errno)); return -1; }
    fseek(in, 0, SEEK_END);
    long size = ftell(in);
    rewind(in);
    f->data = size > 0 ? malloc((size_t)size) : NULL;
    int ok = f->data && fread(f->data, 1, (size_t)size, in) == (size_t)size;
    fclose(in);
    if (!ok || !stbtt_InitFont(&f->info, f->data, stbtt_GetFontOffsetForIndex(f->data, 0))) {
        fprintf(stderr, "font %s: not usable\n", path);
        return -1;
    }
    return 0;
}

/* ASCII text with the baseline at y. align: -1 starts at x0, 0 is centred on it, 1 ends at it. */
static void text(const Font *f, float px, int align, int x0, int y, uint32_t c, const char *s)
{
    float scale = stbtt_ScaleForMappingEmToPixels(&f->info, px), x = 0;
    for (const char *p = s; *p; p++) {
        int adv, lsb;
        stbtt_GetCodepointHMetrics(&f->info, *p, &adv, &lsb);
        x += scale * (float)(adv + (p[1] ? stbtt_GetCodepointKernAdvance(&f->info, *p, p[1]) : 0));
    }
    x = align < 0 ? (float)x0 : align ? (float)x0 - x : (float)x0 - x / 2;
    for (const char *p = s; *p; p++) {
        int gw, gh, ox, oy, adv, lsb;
        float whole = floorf(x);
        unsigned char *g = stbtt_GetCodepointBitmapSubpixel(&f->info, scale, scale, x - whole, 0, *p, &gw, &gh, &ox, &oy);
        for (int j = 0; g && j < gh; j++)
            for (int i = 0; i < gw; i++) {
                int tx = (int)whole + ox + i, ty = y + oy + j;
                if (tx >= 0 && tx < W && ty >= 0 && ty < H) page[ty][tx] = mix(page[ty][tx], c, g[j * gw + i]);
            }
        stbtt_FreeBitmap(g, NULL);
        stbtt_GetCodepointHMetrics(&f->info, *p, &adv, &lsb);
        x += scale * (float)(adv + (p[1] ? stbtt_GetCodepointKernAdvance(&f->info, *p, p[1]) : 0));
    }
}

/* ---- pictures ---- */

typedef struct { unsigned char *rgba; int w, h; } Picture;
static Picture logo_small, logo_large;

/* The banner is optional: it has its own licence, so other versions may have to leave it out. */
static void load_picture(Picture *pic, const char *dir, const char *name)
{
    char path[1200];
    int n;
    snprintf(path, sizeof path, "%s/%s", dir, name);
    pic->rgba = stbi_load(path, &pic->w, &pic->h, &n, 4);
    if (pic->rgba) return;
    pic->w = pic->h = 0;
    fprintf(stderr, "no picture %s: %s\n", path, stbi_failure_reason());
}

static void picture(const Picture *pic, int x0, int y0)
{
    for (int y = 0; y < pic->h; y++)
        for (int x = 0; x < pic->w; x++) {
            const unsigned char *c = pic->rgba + ((size_t)y * (size_t)pic->w + (size_t)x) * 4;
            int px = x0 + x, py = y0 + y;
            if (px >= 0 && px < W && py >= 0 && py < H)
                page[py][px] = mix(page[py][px], (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2], c[3]);
        }
}

/* ---- the page ---- */

typedef struct { int down, x, y; int start_x, start_y; } Touch;

enum { NONE, TOGGLE, CANCEL, SAVE, WALL = 100, BATT = 200 };

/* Minutes; 0 is "Never". Only the times from the MPC's own menu: if the file has another time,
 * the MPC sets it to "Never" when that menu opens. */
static const int minutes[] = { 0, 1, 2, 3, 5, 10 };
enum { CHOICES = sizeof minutes / sizeof minutes[0], LEFT = 60, WIDE = W - 2 * LEFT, SEG_H = 84,
       TOGGLE_Y = 132, WALL_Y = 320, BATT_Y = 502, FOOT_Y = 670, FOOT_H = 92 };

typedef struct {
    Config old, now;
    Touch touch;
    int left;                   /* seconds until the page closes */
    const char *error;          /* shown in place of the settings */
    const char *closing;        /* shown while the page ends */
} Page;

typedef struct { int id, x, y, w, h; } Area;

/* The left edge of one time; seg_x(CHOICES) is the right edge of the row. */
static int seg_x(int i) { return LEFT + i * WIDE / CHOICES; }

static int areas(const Page *p, Area *a)
{
    int n = 0;
    if (p->closing) return 0;
    if (p->error) { a[n++] = (Area){ CANCEL, 490, FOOT_Y, 300, FOOT_H }; return n; }
    if (p->now.installed) a[n++] = (Area){ TOGGLE, LEFT, TOGGLE_Y, W - 2 * LEFT, 104 };
    for (int i = 0; i < CHOICES; i++) a[n++] = (Area){ WALL + i, seg_x(i), WALL_Y, seg_x(i + 1) - seg_x(i), SEG_H };
    for (int i = 0; i < CHOICES; i++) a[n++] = (Area){ BATT + i, seg_x(i), BATT_Y, seg_x(i + 1) - seg_x(i), SEG_H };
    a[n++] = (Area){ CANCEL, 640, FOOT_Y, 280, FOOT_H };
    a[n++] = (Area){ SAVE, 940, FOOT_Y, 280, FOOT_H };
    return n;
}

static int hit(const Page *p, int x, int y)
{
    Area a[32];
    int n = areas(p, a);
    for (int i = 0; i < n; i++)
        if (x >= a[i].x && x < a[i].x + a[i].w && y >= a[i].y && y < a[i].y + a[i].h) return a[i].id;
    return NONE;
}

/* The control that the finger is on, if it also started there. */
static int held(const Page *p)
{
    int id = hit(p, p->touch.x, p->touch.y);
    return id == hit(p, p->touch.start_x, p->touch.start_y) ? id : NONE;
}

static void choices(const char *power, int base, int y, const Page *p, long ms, int press)
{
    char s[96];
    snprintf(s, sizeof s, "%s: minutes until the screen %s", power, p->now.on && p->now.installed ? "turns off" : "dims");
    text(&regular, 32, -1, LEFT, y - 20, 0xc4c6cd, s);
    box(LEFT, y, WIDE, SEG_H, 16, 0x26282e);
    int known = 0;
    for (int i = 0; i < CHOICES; i++) {
        int x = seg_x(i), w = seg_x(i + 1) - x, chosen = ms == minutes[i] * 60000L;
        known |= chosen;
        if (chosen) box(x + 5, y + 5, w - 10, SEG_H - 10, 12, 0xd42a38);
        else if (press == base + i) box(x + 5, y + 5, w - 10, SEG_H - 10, 12, 0x3c3f48);
        if (minutes[i]) snprintf(s, sizeof s, "%d", minutes[i]); else snprintf(s, sizeof s, "Never");
        text(&semibold, 36, 0, x + w / 2, y + 55, chosen ? 0xffffff : 0xdcdde2, s);
    }
    if (!known) {
        if (ms > 0) snprintf(s, sizeof s, "now %.3g", (double)ms / 60000); else snprintf(s, sizeof s, "now: MPC default");
        text(&regular, 28, 1, W - LEFT, y - 20, 0xffc24a, s);
    }
}

static void button(const char *label, int x, int w, int pressed, int main_one)
{
    box(x, FOOT_Y, w, FOOT_H, 16, main_one ? (pressed ? 0x9e1c27 : 0xd42a38) : (pressed ? 0x50535d : 0x363942));
    text(&semibold, 40, 0, x + w / 2, FOOT_Y + 60, 0xffffff, label);
}

static void draw(const Page *p)
{
    char s[96];
    int press = p->touch.down ? held(p) : NONE;
    fill(0x15161a);
    if (p->closing) {
        if (!logo_large.rgba) text(&semibold, 104, 0, W / 2, 375, 0xf2f2f4, "Blackout");
        picture(&logo_large, (W - logo_large.w) / 2, 340 - logo_large.h / 2);
        text(&regular, 40, 0, W / 2, 540, 0xc4c6cd, p->closing);
        return;
    }
    text(&semibold, 60, -1, LEFT, 92, 0xf2f2f4, "Blackout");
    snprintf(s, sizeof s, "MPC returns in %d s without saving", p->left);
    text(&regular, 28, 1, W - LEFT, 86, 0x9a9da8, s);
    if (p->error) {
        text(&semibold, 48, 0, W / 2, 340, 0xffc24a, p->error == err_partly ? "Partly saved" : "Not saved");
        text(&regular, 36, 0, W / 2, 420, 0xdcdde2, p->error);
        button("Back to MPC", 490, 300, press == CANCEL, 0);
        return;
    }

    const Config *c = &p->now;
    box(LEFT, TOGGLE_Y, W - 2 * LEFT, 104, 16, press == TOGGLE ? 0x30333a : 0x26282e);
    text(&semibold, 38, -1, LEFT + 28, TOGGLE_Y + 48, 0xf2f2f4, "Turn the screen off when idle");
    const char *note = !c->installed ? "Some files of Blackout are missing. Install it again."
                     : c->on && !c->scripts ? "Also turn on Preferences > Enhancements > Unverified Controller Scripts."
                     : c->on ? "The screen goes black. Touch it to turn it on." : "The screen only dims, as Akai made it.";
    text(&regular, 27, -1, LEFT + 28, TOGGLE_Y + 85, !c->installed || (c->on && !c->scripts) ? 0xffc24a : 0xa9acb6, note);
    if (c->installed) {
        int x = W - LEFT - 28 - 120, y = TOGGLE_Y + 22;
        text(&semibold, 32, 1, x - 22, y + 42, 0xdcdde2, c->on ? "On" : "Off");
        box(x, y, 120, 60, 30, c->on ? 0xd42a38 : 0x4b4e58);
        box(c->on ? x + 65 : x + 5, y + 5, 50, 50, 25, 0xffffff);
    }
    choices("Wall power", WALL, WALL_Y, p, c->wall, press);
    choices("Battery", BATT, BATT_Y, p, c->batt, press);
    picture(&logo_small, LEFT, FOOT_Y + (FOOT_H - logo_small.h) / 2);     /* as high as the buttons */
    button("Cancel", 640, 280, press == CANCEL, 0);
    button("Save", 940, 280, press == SAVE, 1);
}

/* Changes the page for one control. Returns the control if the main loop must act on it. */
static int act(Page *p, int id)
{
    if (id == TOGGLE) p->now.on = !p->now.on;
    else if (id >= WALL && id < WALL + CHOICES) p->now.wall = minutes[id - WALL] * 60000L;
    else if (id >= BATT && id < BATT + CHOICES) p->now.batt = minutes[id - BATT] * 60000L;
    else return id;
    return NONE;
}

/* ---- screen ---- */

typedef struct { int fd; uint32_t fb, crtc, conn, pitch, w, h; uint8_t *px; size_t size; } Screen;

static int screen_open(Screen *s)
{
    drmModeRes *res = NULL;
    drmModeConnector *conn = NULL;
    s->fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
    if (s->fd < 0) { perror("screen: /dev/dri/card0"); return -1; }

    /* MPC or the start-up picture can need a moment to let the screen go. */
    int master = -1;
    for (int i = 0; i < 50 && !stopping; i++) {
        if ((master = drmSetMaster(s->fd)) == 0) break;
        usleep(100000);
    }
    if (master) { perror("screen: in use by another program"); return -1; }

    res = drmModeGetResources(s->fd);
    for (int i = 0; res && i < res->count_connectors && !conn; i++) {
        drmModeConnector *c = drmModeGetConnector(s->fd, res->connectors[i]);
        if (c && c->connection == DRM_MODE_CONNECTED && c->count_modes > 0) conn = c;
        else if (c) drmModeFreeConnector(c);
    }
    if (!conn) { fprintf(stderr, "screen: no connected panel\n"); return -1; }

    drmModeModeInfo mode = conn->modes[0];
    s->conn = conn->connector_id;
    drmModeEncoder *e = conn->encoder_id ? drmModeGetEncoder(s->fd, conn->encoder_id) : NULL;
    if (e) { s->crtc = e->crtc_id; drmModeFreeEncoder(e); }
    for (int i = 0; !s->crtc && i < conn->count_encoders; i++) {
        e = drmModeGetEncoder(s->fd, conn->encoders[i]);
        for (int j = 0; e && j < res->count_crtcs && !s->crtc; j++)
            if (e->possible_crtcs & (1u << j)) s->crtc = res->crtcs[j];
        if (e) drmModeFreeEncoder(e);
    }
    drmModeFreeConnector(conn);
    drmModeFreeResources(res);
    if (mode.hdisplay != H || mode.vdisplay != W) {
        fprintf(stderr, "screen: %ux%u, expected %dx%d\n", mode.hdisplay, mode.vdisplay, H, W);
        return -1;
    }

    struct drm_mode_create_dumb cd = { .width = mode.hdisplay, .height = mode.vdisplay, .bpp = 32 };
    if (drmIoctl(s->fd, DRM_IOCTL_MODE_CREATE_DUMB, &cd)) { perror("screen: buffer"); return -1; }
    if (drmModeAddFB(s->fd, cd.width, cd.height, 24, 32, cd.pitch, cd.handle, &s->fb)) { perror("screen: framebuffer"); return -1; }
    struct drm_mode_map_dumb md = { .handle = cd.handle };
    if (drmIoctl(s->fd, DRM_IOCTL_MODE_MAP_DUMB, &md)) { perror("screen: map"); return -1; }
    s->px = mmap(NULL, cd.size, PROT_READ | PROT_WRITE, MAP_SHARED, s->fd, (off_t)md.offset);
    if (s->px == MAP_FAILED) { perror("screen: mmap"); return -1; }
    s->size = cd.size; s->pitch = cd.pitch; s->w = cd.width; s->h = cd.height;
    memset(s->px, 0, s->size);
    if (drmModeSetCrtc(s->fd, s->crtc, s->fb, 0, 0, &s->conn, 1, &mode)) { perror("screen: set mode"); return -1; }
    return 0;
}

/* Landscape (x, y) goes to portrait (y, 1279 - x). */
static void turn(uint8_t *px, uint32_t pitch)
{
    for (int x = 0; x < W; x++) {
        uint32_t *row = (uint32_t *)(void *)(px + (size_t)(W - 1 - x) * pitch);
        for (int y = 0; y < H; y++) row[y] = page[y][x];
    }
}

static void screen_show(Screen *s)
{
    turn(s->px, s->pitch);
    drmModeClip all = { 0, 0, (uint16_t)s->w, (uint16_t)s->h };
    drmModeDirtyFB(s->fd, s->fb, &all, 1);      /* not all drivers need it; an error is harmless */
}

/* ---- touch ---- */

#define SLOTS 10
typedef struct { int fd, slot, active, id[SLOTS], rx[SLOTS], ry[SLOTS]; } Panel;

static int panel_open(Panel *p)
{
    char path[32], name[64];
    memset(p, 0, sizeof *p);
    p->active = -1;
    for (int i = 0; i < SLOTS; i++) p->id[i] = -1;
    for (int i = 0; i < 16; i++) {
        snprintf(path, sizeof path, "/dev/input/event%d", i);
        p->fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (p->fd < 0) continue;
        memset(name, 0, sizeof name);
        ioctl(p->fd, EVIOCGNAME(sizeof name - 1), name);
        if (strstr(name, "ILI210x")) {
            /* The kernel does not repeat an unchanged position, so read the last ones now. */
            struct { __s32 code, v[SLOTS]; } m;
            m.code = ABS_MT_POSITION_X;
            if (ioctl(p->fd, EVIOCGMTSLOTS(sizeof m), &m) >= 0) memcpy(p->rx, m.v, sizeof p->rx);
            m.code = ABS_MT_POSITION_Y;
            if (ioctl(p->fd, EVIOCGMTSLOTS(sizeof m), &m) >= 0) memcpy(p->ry, m.v, sizeof p->ry);
            struct input_absinfo slot;
            if (ioctl(p->fd, EVIOCGABS(ABS_MT_SLOT), &slot) >= 0 && slot.value >= 0 && slot.value < SLOTS) p->slot = slot.value;
            return 0;
        }
        close(p->fd);
    }
    p->fd = -1;
    fprintf(stderr, "touch: touchscreen not found\n");
    return -1;
}

/* One event. Returns 1 when a finger went down, 2 when it went up, else 0. */
static int panel_event(Panel *p, Touch *t, const struct input_event *e)
{
    if (e->type == EV_ABS) {
        if (e->code == ABS_MT_SLOT) { p->slot = e->value; return 0; }
        if (p->slot < 0 || p->slot >= SLOTS) return 0;
        if (e->code == ABS_MT_TRACKING_ID) p->id[p->slot] = e->value;
        else if (e->code == ABS_MT_POSITION_X) p->rx[p->slot] = e->value;
        else if (e->code == ABS_MT_POSITION_Y) p->ry[p->slot] = e->value;
        return 0;
    }
    if (e->type != EV_SYN || e->code != SYN_REPORT) return 0;

    if (p->active >= 0 && p->id[p->active] < 0) {           /* the finger went up */
        p->active = -1;
        t->down = 0;
        return 2;
    }
    int first = 0;
    for (int i = 0; p->active < 0 && i < SLOTS; i++) if (p->id[i] >= 0) { p->active = i; first = 1; }
    if (p->active >= 0) {
        t->x = (2047 - p->ry[p->active]) * W / 2048;
        t->y = p->rx[p->active] * H / 2048;
        if (first) { t->down = 1; t->start_x = t->x; t->start_y = t->y; return 1; }
    }
    return 0;
}

/* ---- main ---- */

static int backlight_get(void)
{
    int v = -1;
    FILE *f = fopen(BACKLIGHT, "r");
    if (f) { if (fscanf(f, "%d", &v) != 1) v = -1; fclose(f); }
    return v;
}

static void backlight_set(int v)
{
    FILE *f = fopen(BACKLIGHT, "w");
    if (f) { fprintf(f, "%d", v); fclose(f); }
}

/* If the screen is off or dim, use the MPC's "Brightest". */
static void backlight_wake(void)
{
    int v = backlight_get();
    if (v >= 0 && v < 5) backlight_set(29);
}

static int write_ppm(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return 1; }
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        unsigned char c[3] = { (unsigned char)(page[y][x] >> 16), (unsigned char)(page[y][x] >> 8), (unsigned char)page[y][x] };
        fwrite(c, 1, 3, f);
    }
    return fclose(f) ? 1 : 0;
}

int main(int argc, char **argv)
{
    int limit = 120, self_test = 0, uninstall = 0, refresh = 0;
    const char *render = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--self-test")) self_test = 1;
        else if (!strcmp(argv[i], "--render") && i + 1 < argc) render = argv[++i];
        else if (!strcmp(argv[i], "--uninstall")) uninstall = 1;
        else if (!strcmp(argv[i], "--refresh")) refresh = 1;
        else if (!strcmp(argv[i], "--wake")) { backlight_wake(); return 0; }
        else if (!strcmp(argv[i], "--seconds") && i + 1 < argc) limit = atoi(argv[++i]);
        else { fprintf(stderr, "unknown option %s\n", argv[i]); return 2; }
    }
    if (limit < 5) limit = 5;

    /* The fonts are next to the program. */
    char dir[1024];
    ssize_t n = readlink("/proc/self/exe", dir, sizeof dir - 1);
    if (n <= 0) { perror("program folder"); return 1; }
    dir[n] = 0;
    char *slash = strrchr(dir, '/');
    if (slash) *slash = 0;
    app_dir = dir;
    if (uninstall) {
        int bad = remove_all();
        backlight_wake();
        sync();
        puts(bad ? "blackout: some files could not be removed" : "blackout: removed the start-up script, the rule and the settings backup");
        return bad ? 1 : 0;
    }
    if (refresh) {
        Config c;
        config_read(&c);
        int bad = c.on && script_add();
        sync();
        puts(bad ? "blackout: the start-up script could not be updated" : c.on ? "Blackout is on." : "Blackout is off. Open it on the MPC to turn it on.");
        return bad ? 1 : 0;
    }
    if (load_font(&regular, dir, "TitilliumWeb-Regular.ttf") || load_font(&semibold, dir, "TitilliumWeb-SemiBold.ttf")) return 1;
    load_picture(&logo_small, dir, "logo-small.png");
    load_picture(&logo_large, dir, "logo-large.png");

    Page page_state = { .left = limit };
    Page *p = &page_state;
    p->error = config_read(&p->old);
    p->now = p->old;
    if (self_test) p->error = NULL;             /* draw the full page */
    draw(p);
    if (getenv("BLACKOUT_CLOSING")) { p->closing = "Saved. Starting MPC..."; draw(p); }    /* for --render */
    if (render) return write_ppm(render);
    if (self_test) { puts("blackout: self-test OK"); return 0; }

    struct sigaction sa = { .sa_handler = on_signal };
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    setvbuf(stdout, NULL, _IOLBF, 0);

    Panel panel;
    Screen screen = { 0 };
    if (panel_open(&panel)) return 1;           /* without touch the page cannot be used */
    if (screen_open(&screen)) return 1;
    backlight_wake();
    screen_show(&screen);
    printf("blackout: running, on=%d wall=%ld battery=%ld\n", p->old.on, p->old.wall, p->old.batt);

    const char *why = "stopped";
    double last = now_s();
    int leave = 0;
    while (!stopping && !leave) {
        struct pollfd pf = { .fd = panel.fd, .events = POLLIN };
        int ready = poll(&pf, 1, 100), changed = 0;
        if (ready > 0 && pf.revents & (POLLERR | POLLHUP | POLLNVAL)) { why = "touchscreen lost"; break; }
        struct input_event e[64];
        ssize_t got;
        while (ready > 0 && !leave && (got = read(panel.fd, e, sizeof e)) > 0)
            for (size_t i = 0; i < (size_t)got / sizeof e[0] && !leave; i++) {
                int what = panel_event(&panel, &p->touch, &e[i]), id = NONE;
                if (e[i].type == EV_SYN) { changed = 1; last = now_s(); }
                if (what == 2) id = act(p, held(p));
                if (id == CANCEL) { leave = 1; why = "Cancel"; }
                if (id == SAVE) {
                    p->error = config_write(&p->old, &p->now);
                    if (p->error) printf("blackout: not saved: %s\n", p->error);
                    else {
                        leave = 1; why = "Save";
                        printf("blackout: saved, on=%d wall=%ld battery=%ld\n", p->now.on, p->now.wall, p->now.batt);
                    }
                }
            }
        int left = limit - (int)(now_s() - last);
        if (left <= 0) { why = "time limit"; break; }
        if (left != p->left) { p->left = left; changed = 1; }
        if (changed && !leave) {
            draw(p);
            screen_show(&screen);
        }
    }
    printf("blackout: end (%s)\n", why);
    p->closing = !strcmp(why, "Save") ? "Saved. Starting MPC..."
               : p->error == err_partly ? "Starting MPC..." : "Nothing changed. Starting MPC...";
    draw(p);
    screen_show(&screen);
    usleep(1500000);
    munmap(screen.px, screen.size);
    drmModeRmFB(screen.fd, screen.fb);
    drmDropMaster(screen.fd);
    close(screen.fd);
    close(panel.fd);
    return 0;
}
