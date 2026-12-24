/* Blackout, test version: shows one full-screen page with an Exit button.
 *
 *   blackout --self-test          check fonts and drawing; needs no screen
 *   blackout --render FILE.ppm    write the page to a picture; needs no screen
 *   blackout --seconds N          run; end after N seconds without a touch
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
#pragma GCC diagnostic pop

#define W 1280
#define H 800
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

/* ASCII text, centred on cx, with the baseline at y. */
static void text(const Font *f, float px, int cx, int y, uint32_t c, const char *s)
{
    float scale = stbtt_ScaleForMappingEmToPixels(&f->info, px), x = 0;
    for (const char *p = s; *p; p++) {
        int adv, lsb;
        stbtt_GetCodepointHMetrics(&f->info, *p, &adv, &lsb);
        x += scale * (float)(adv + (p[1] ? stbtt_GetCodepointKernAdvance(&f->info, *p, p[1]) : 0));
    }
    x = (float)cx - x / 2;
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

/* ---- the page ---- */

enum { EXIT_X = 440, EXIT_Y = 500, EXIT_W = 400, EXIT_H = 130 };

typedef struct { int down, x, y; int start_x, start_y; } Touch;

static int in_exit(int x, int y)
{
    return x >= EXIT_X && x < EXIT_X + EXIT_W && y >= EXIT_Y && y < EXIT_Y + EXIT_H;
}

static void draw(const Touch *t, int left, int leaving)
{
    char line[80];
    fill(0x15161a);
    text(&semibold, 104, W / 2, 235, 0xf2f2f4, "Blackout");
    if (leaving) {
        text(&regular, 40, W / 2, 420, 0xb9bbc3, "Starting MPC...");
        return;
    }
    text(&regular, 38, W / 2, 325, 0xb9bbc3, "Test screen. The MPC app has stopped.");
    int pressed = t->down && in_exit(t->start_x, t->start_y) && in_exit(t->x, t->y);
    box(EXIT_X, EXIT_Y, EXIT_W, EXIT_H, 20, pressed ? 0x9e1c27 : 0xd42a38);
    text(&semibold, 54, W / 2, EXIT_Y + 84, 0xffffff, "Exit");
    snprintf(line, sizeof line, "MPC returns in %d s if you do not touch the screen.", left);
    text(&regular, 32, W / 2, 725, 0x8d909b, line);
    if (t->down) box(t->x - 22, t->y - 22, 44, 44, 22, 0xffc24a);   /* shows where the touch is */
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

/* One event. Returns 1 when the Exit button was pressed and released. */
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
        return in_exit(t->start_x, t->start_y) && in_exit(t->x, t->y);
    }
    int first = 0;
    for (int i = 0; p->active < 0 && i < SLOTS; i++) if (p->id[i] >= 0) { p->active = i; first = 1; }
    if (p->active >= 0) {
        t->x = (2047 - p->ry[p->active]) * W / 2048;
        t->y = p->rx[p->active] * H / 2048;
        if (first) { t->down = 1; t->start_x = t->x; t->start_y = t->y; }
    }
    return 0;
}

/* ---- main ---- */

static void wake_backlight(void)
{
    int v = -1;
    FILE *f = fopen(BACKLIGHT, "r");
    if (f) { if (fscanf(f, "%d", &v) != 1) v = -1; fclose(f); }
    if (v >= 0 && v < 5 && (f = fopen(BACKLIGHT, "w"))) { fputs("28", f); fclose(f); }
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
    int limit = 60, self_test = 0;
    const char *render = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--self-test")) self_test = 1;
        else if (!strcmp(argv[i], "--render") && i + 1 < argc) render = argv[++i];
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
    if (load_font(&regular, dir, "TitilliumWeb-Regular.ttf") || load_font(&semibold, dir, "TitilliumWeb-SemiBold.ttf")) return 1;

    Touch touch = { 0 };
    draw(&touch, limit, 0);
    if (render) return write_ppm(render);
    if (self_test) { puts("blackout: self-test OK"); return 0; }

    struct sigaction sa = { .sa_handler = on_signal };
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    setvbuf(stdout, NULL, _IOLBF, 0);

    Panel panel;
    Screen screen = { 0 };
    if (panel_open(&panel)) return 1;           /* without touch there is no Exit button */
    if (screen_open(&screen)) return 1;
    wake_backlight();
    screen_show(&screen);
    puts("blackout: running");

    const char *why = "stopped";
    double last = now_s();
    int shown = limit, leave = 0;
    while (!stopping && !leave) {
        struct pollfd pf = { .fd = panel.fd, .events = POLLIN };
        int ready = poll(&pf, 1, 100), changed = 0;
        if (ready > 0 && pf.revents & (POLLERR | POLLHUP | POLLNVAL)) { why = "touchscreen lost"; break; }
        struct input_event e[64];
        ssize_t got;
        while (ready > 0 && !leave && (got = read(panel.fd, e, sizeof e)) > 0)
            for (size_t i = 0; i < (size_t)got / sizeof e[0] && !leave; i++) {
                if (panel_event(&panel, &touch, &e[i])) { leave = 1; why = "Exit"; }
                if (e[i].type == EV_SYN) { changed = 1; last = now_s(); }
            }
        int left = limit - (int)(now_s() - last);
        if (left <= 0) { why = "time limit"; break; }
        if (left != shown) { shown = left; changed = 1; }
        if (changed && !leave) { draw(&touch, left, 0); screen_show(&screen); }
    }
    printf("blackout: end (%s)\n", why);
    touch.down = 0;
    draw(&touch, 0, 1);
    screen_show(&screen);
    usleep(300000);
    munmap(screen.px, screen.size);
    drmModeRmFB(screen.fd, screen.fb);
    drmDropMaster(screen.fd);
    close(screen.fd);
    close(panel.fd);
    return 0;
}
