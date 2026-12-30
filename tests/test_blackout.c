/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Xander Soldaat (electric tapioca) */
/* Runs without an MPC. The files are in a new folder in /tmp (BLACKOUT_ROOT),
 * which goes away with the build container. */
#define main blackout_main
#include "blackout.c"
#undef main

static int failed;
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); failed = 1; } } while (0)

/* ---- touch ---- */
static Panel p;
static Touch t;
static int ev(int type, int code, int v)
{
    struct input_event e = { 0 };
    e.type = (__u16)type; e.code = (__u16)code; e.value = v;
    return panel_event(&p, &t, &e);
}
static int to(int x, int y)
{
    ev(EV_ABS, ABS_MT_POSITION_X, y * 2048 / H);
    ev(EV_ABS, ABS_MT_POSITION_Y, 2047 - x * 2048 / W);
    return ev(EV_SYN, SYN_REPORT, 0);
}
static int down(int x, int y) { ev(EV_ABS, ABS_MT_TRACKING_ID, 7); return to(x, y); }
static int up(void) { ev(EV_ABS, ABS_MT_TRACKING_ID, -1); return ev(EV_SYN, SYN_REPORT, 0); }

/* What the main loop does for one tap that can slide. */
static int tap(Page *g, int x0, int y0, int x1, int y1)
{
    CHECK(down(x0, y0) == 1);
    if (x1 != x0 || y1 != y0) CHECK(to(x1, y1) == 0);
    CHECK(up() == 2);
    g->touch = t;
    return act(g, held(g));
}

/* ---- files ---- */
static void put(const char *path, const char *s) { FILE *f = fopen(at(path), "wb"); CHECK(f); if (f) { fputs(s, f); fclose(f); } }
static int same(const char *path, const char *s)
{
    size_t n; char *r = read_file(at(path), &n);
    int ok = r && !strcmp(r, s);
    free(r);
    return ok;
}
#define HEAD "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n\n<PROPERTIES>\n  <VALUE name=\"folder1\" val=\"/a &quot;b&quot; %s %d\"/>\n" \
             "  <VALUE name=\"ScreensaverPreventer.Behaviour\" val=\"1\"/>\n"
#define UCS  "  <VALUE name=\"Enhancements.UnverifiedControllerScripts\" val=\"1\"/>\n"
#define TAIL "  <VALUE name=\"z\">\n    <X/>\n  </VALUE>\n</PROPERTIES>\n"
#define WALLV(v) "  <VALUE name=\"TUI.Screensaver.Timeout\" val=\"" v "\"/>\n"
#define BATTV(v) "  <VALUE name=\"TUI.Screensaver.BatteryTimeout\" val=\"" v "\"/>\n"

int main(void)
{
    /* touch */
    memset(&p, 0, sizeof p); p.active = -1;
    for (int i = 0; i < SLOTS; i++) p.id[i] = -1;
    CHECK(up() == 0);                                       /* the finger that pressed the tile */
    Page g = { .left = 9, .now = { .on = 1, .installed = 1, .scripts = 1, .wall = 0, .batt = 600000 } };
    CHECK(tap(&g, 1100, 180, 1100, 180) == NONE && !g.now.on);
    CHECK(tap(&g, 100, 180, 100, 180) == NONE && g.now.on);
    for (int i = 0; i < CHOICES; i++) {
        int x = (seg_x(i) + seg_x(i + 1)) / 2;
        CHECK(tap(&g, x, WALL_Y + 40, x, WALL_Y + 40) == NONE && g.now.wall == minutes[i] * 60000L);
        CHECK(tap(&g, x, BATT_Y + 40, x, BATT_Y + 40) == NONE && g.now.batt == minutes[i] * 60000L);
    }
    CHECK(tap(&g, 100, WALL_Y + 40, 400, WALL_Y + 40) == NONE && g.now.wall == 600000);     /* a slide does nothing */
    CHECK(tap(&g, 200, 710, 200, 710) == NONE);
    CHECK(tap(&g, 780, 710, 780, 710) == CANCEL);
    CHECK(tap(&g, 1080, 710, 1080, 710) == SAVE);
    CHECK(tap(&g, 1080, 710, 780, 710) == NONE);
    CHECK(tap(&g, 10, 10, 1080, 710) == NONE);
    CHECK(seg_x(0) == LEFT && seg_x(CHOICES) == 940 + 280);  /* rows and Save end at the same place */
    g.error = "x"; CHECK(tap(&g, 1080, 710, 1080, 710) == NONE); CHECK(tap(&g, 640, 710, 640, 710) == CANCEL);
    g.error = NULL; g.now.installed = 0; g.now.on = 0;
    CHECK(tap(&g, 1100, 180, 1100, 180) == NONE && !g.now.on);

    /* the page turned to the portrait panel */
    static uint32_t b[W][H];
    page[0][0] = 1; page[0][W - 1] = 2; page[H - 1][0] = 3;
    turn((uint8_t *)b, H * 4);
    CHECK(b[W - 1][0] == 1 && b[0][0] == 2 && b[W - 1][H - 1] == 3);

    /* settings */
    char root[] = "/tmp/blackout-test-XXXXXX", cmd[2048];
    CHECK(mkdtemp(root) != NULL);
    setenv("BLACKOUT_ROOT", root, 1);
    snprintf(cmd, sizeof cmd, "mkdir -p '%s/data/Settings/MPC' '%s/nvme/MPC Documents/Devices/Screen Off' '%s/run'", root, root, root);
    CHECK(system(cmd) == 0);
    Config a, n;
    const char *before = HEAD WALLV("0") BATTV("600000") UCS TAIL;
    CHECK(config_read(&a) != NULL);                         /* no settings file */
    put(SETTINGS, before);
    CHECK(chmod(at(SETTINGS), 0640) == 0);
    CHECK(!config_read(&a) && a.wall == 0 && a.batt == 600000 && a.scripts && !a.installed && !a.on);

    n = a; CHECK(!config_write(&a, &n) && same(SETTINGS, before) && !exists(at(SETTINGS ".blackout-backup")));
    n.wall = 900000; CHECK(!config_write(&a, &n));
    CHECK(same(SETTINGS, HEAD WALLV("900000") BATTV("600000") UCS TAIL));
    CHECK(same(SETTINGS ".blackout-backup", before) && !exists(at(SETTINGS ".blackout-new")));
    struct stat st; CHECK(!stat(at(SETTINGS), &st) && (st.st_mode & 0777) == 0640);
    config_read(&a); n = a; n.wall = 60000; n.batt = 0;
    CHECK(!config_write(&a, &n) && same(SETTINGS, HEAD WALLV("60000") BATTV("0") UCS TAIL));

    put(SETTINGS, HEAD UCS TAIL);                           /* settings that are not in the file yet */
    CHECK(!config_read(&a) && a.wall == -1 && a.batt == -1);
    n = a; n.wall = 300000;
    CHECK(!config_write(&a, &n) && same(SETTINGS, HEAD UCS "  <VALUE name=\"z\">\n    <X/>\n  </VALUE>\n" WALLV("300000") "</PROPERTIES>\n"));

    const char *bad[] = { "", "hello", HEAD WALLV("0") WALLV("1") BATTV("0") TAIL, HEAD WALLV("abc") BATTV("0") "cut off" };
    for (int i = 0; i < 4; i++) {                           /* unknown files stay as they are */
        put(SETTINGS, bad[i]); config_read(&a); n = a; n.wall = 120000;
        CHECK(config_write(&a, &n) != NULL); CHECK(same(SETTINGS, bad[i]));
    }

    /* on and off */
    put(SETTINGS, before);
    char app[64];
    snprintf(app, sizeof app, "%s/app", root);
    app_dir = app;
    CHECK(!config_read(&a) && !a.installed && !a.on);
    n = a; CHECK(!config_write(&a, &n));                    /* our files are missing: off, no error */
    snprintf(cmd, sizeof cmd, "mkdir -p '%s/app/screen-off'", root); CHECK(system(cmd) == 0);
    put("/app/screen-off/screenOff.ini", "[info]\n"); put("/app/screen-off/screenOff.lua", "lua\n"); put("/app/screen-off/screenoff_helper.so", "so\n");
    CHECK(!exists(at(DEVICE)) && rmdir(at(DEVICES)) == 0);          /* a new MPC has no "Devices" */
    CHECK(!config_read(&a) && a.installed && !a.on);
    n = a; n.on = 1; CHECK(!config_write(&a, &n) && same(RULE_FILE, rule_text));
    CHECK(same(DEVICE "/screenOff.ini", "[info]\n") && same(DEVICE "/screenOff.lua", "lua\n") && same(DEVICE "/screenoff_helper.so", "so\n"));
    CHECK(!config_read(&a) && a.installed && a.on && same(SETTINGS, before));
    put(DEVICE "/screenOff.lua", "older\n");
    n = a; CHECK(!config_write(&a, &n) && same(DEVICE "/screenOff.lua", "lua\n"));   /* Save also updates */
    put(DEVICE "/screenOff.ini.off", "older version\n");
    n.on = 0; CHECK(!config_write(&a, &n) && !exists(at(RULE_FILE)) && !exists(at(DEVICE)) && exists(at(DEVICES)));
    CHECK(!config_read(&a) && a.installed && !a.on);
    CHECK(script_remove() == 0);                            /* nothing there: no error */

    /* a Save that fails halfway puts everything back */
    CHECK(unlink(at("/app/screen-off/screenOff.ini")) == 0);        /* the files go in, but the last one fails */
    n = a; n.on = 1; n.wall = 120000; n.batt = 60000;
    CHECK(config_write(&a, &n) != NULL && same(SETTINGS, before));
    CHECK(!exists(at(DEVICE)) && !exists(at(RULE_FILE)));
    put("/app/screen-off/screenOff.ini", "[info]\n");
    CHECK(!config_write(&a, &n) && same(SETTINGS, HEAD WALLV("120000") BATTV("60000") UCS TAIL));   /* again: good */
    put(SETTINGS, before);
    CHECK(!config_read(&a) && a.on);
    CHECK(unlink(at(DEVICE "/screenOff.lua")) == 0 && mkdir(at(DEVICE "/screenOff.lua"), 0755) == 0);
    n = a; n.on = 0; n.wall = 120000;                       /* off fails, and on again fails too */
    CHECK(config_write(&a, &n) == err_partly && same(SETTINGS, before));
    CHECK(rmdir(at(DEVICE "/screenOff.lua")) == 0);
    CHECK(script_remove() == 0);

    CHECK(script_add() == 0); put(DEVICE "/mine.txt", "x"); /* a file that is not ours stays */
    CHECK(script_remove() == 0 && exists(at(DEVICE "/mine.txt")) && !exists(at(DEVICE "/screenOff.ini")));

    /* uninstall */
    put(DEVICE "/screenOff.ini", "[info]\n"); put(BACKUP, "old"); put(UI_LOG, "log"); put(SETTINGS "-other", "x");
    CHECK(rule_write(at(RULE_DIR0), at(RULE_DIR), at(RULE_FILE)) == 0);
    n = a; n.on = 0; CHECK(!config_write(&a, &n) && exists(at(BACKUP)));    /* turning off keeps the backup */
    CHECK(script_add() == 0 && remove_all() == 0);
    CHECK(!exists(at(DEVICE "/screenOff.ini")) && !exists(at(RULE_FILE)) && !exists(at(BACKUP)) && !exists(at(UI_LOG)));
    CHECK(same(SETTINGS, before) && exists(at(SETTINGS "-other")) && exists(at(DEVICE "/mine.txt")));
    CHECK(remove_all() == 0);                               /* a second time: no error */

    puts(failed ? "tests: FAILED" : "tests: OK");
    return failed;
}
