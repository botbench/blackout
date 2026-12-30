/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Xander Soldaat (electric tapioca) */
/* Reads and changes the settings. Everything here runs while MPC is stopped. */
#ifndef BLACKOUT_CONFIG_H
#define BLACKOUT_CONFIG_H
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rule.h"

#define SETTINGS "/data/Settings/MPC/MPC.settings"
#define DEVICES  "/nvme/MPC Documents/Devices"
#define DEVICE   DEVICES "/Screen Off"
#define BACKUP   SETTINGS ".blackout-backup"
#define UI_LOG   "/run/blackout-ui.log"
#define UI_LOCK  "/run/blackout-ui.lock"
#define KEY_WALL "TUI.Screensaver.Timeout"
#define KEY_BATT "TUI.Screensaver.BatteryTimeout"
#define KEY_UCS  "Enhancements.UnverifiedControllerScripts"

typedef struct {
    int on;             /* the start-up script is active */
    int installed;      /* our own copy of the start-up script is there */
    int scripts;        /* MPC allows unsigned scripts: 1 yes, 0 no */
    long wall, batt;    /* milliseconds; 0 = never; -1 = not in the file */
} Config;

/* BLACKOUT_ROOT puts all paths in another folder. For the tests only. */
static const char *at(const char *path)
{
    static char buf[4][1024];
    static int i;
    const char *root = getenv("BLACKOUT_ROOT");
    if (!root) return path;
    i = (i + 1) % 4;
    snprintf(buf[i], sizeof buf[i], "%s%s", root, path);
    return buf[i];
}

static char *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    char *s = n >= 0 && n < 16 << 20 ? malloc((size_t)n + 1) : NULL;
    if (s && fread(s, 1, (size_t)n, f) != (size_t)n) { free(s); s = NULL; }
    fclose(f);
    if (s) { s[n] = 0; *size = (size_t)n; }
    return s;
}

/* Finds the text between the quotes of val="..." for one setting.
 * Returns 1 found, 0 not in the file, -1 found but not as expected. */
static int find_value(const char *s, const char *key, const char **from, const char **to)
{
    char name[128];
    snprintf(name, sizeof name, "<VALUE name=\"%s\"", key);
    const char *p = strstr(s, name);
    if (!p) return 0;
    if (strstr(p + 1, name)) return -1;
    p += strlen(name);
    p += strspn(p, " \t\r\n");
    if (strncmp(p, "val=\"", 5)) return -1;
    *from = p + 5;
    *to = strchr(*from, '"');
    return *to && *to - *from < 20 ? 1 : -1;
}

static long get_value(const char *s, const char *key)
{
    const char *a, *b;
    char *end;
    if (find_value(s, key, &a, &b) != 1) return -1;
    long v = strtol(a, &end, 10);
    return end == b && end != a && v >= 0 ? v : -1;
}

/* New copy of the text with one changed value. NULL if the text is not as expected. */
static char *set_value(const char *s, const char *key, long v)
{
    const char *a, *b;
    size_t len = strlen(s), room = len + 256;
    char *out = malloc(room);
    int r = find_value(s, key, &a, &b);
    if (out && r == 1) {
        snprintf(out, room, "%.*s%ld%s", (int)(a - s), s, v, b);
        return out;
    }
    if (out && r == 0) {        /* MPC leaves out settings that never changed */
        const char *e = strstr(s, "</PROPERTIES>");
        if (e) {
            snprintf(out, room, "%.*s  <VALUE name=\"%s\" val=\"%ld\"/>\n%s", (int)(e - s), s, key, v, e);
            return out;
        }
    }
    free(out);
    return NULL;
}

/* Writes a complete new file next to the old one, then swaps them, so a power loss leaves one good file. */
static int replace_file(const char *path, const char *data, size_t size, const struct stat *like)
{       /* like: copy owner and permissions from this; NULL = leave them */
    char tmp[1100], dir[1100];
    snprintf(tmp, sizeof tmp, "%s.blackout-new", path);
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) return -1;
    int bad = 0;
    for (size_t done = 0; done < size && !bad;) {
        ssize_t n = write(fd, data + done, size - done);
        if (n > 0) done += (size_t)n; else if (errno != EINTR) bad = 1;
    }
    if (like && (fchmod(fd, like->st_mode & 07777) || fchown(fd, like->st_uid, like->st_gid))) bad = 1;
    if (fsync(fd)) bad = 1;
    if (close(fd)) bad = 1;
    if (bad || rename(tmp, path)) { unlink(tmp); return -1; }
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash) *slash = 0;
    if ((fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC)) >= 0) { fsync(fd); close(fd); }
    return 0;
}

static int exists(const char *path) { return access(path, F_OK) == 0; }

/* The start-up script is a folder in MPC's "Devices". Blackout puts it there when it is turned on and
 * takes it away when it is turned off, so the launcher folder holds everything. */
static const char *app_dir = ".";       /* the launcher folder */
static const char *const script_files[] = { "screenoff_helper.so", "screenOff.lua", "screenOff.ini" };
enum { SCRIPT_FILES = 3 };              /* the .ini is last: MPC looks for that one */

static void script_path(char *out, size_t room, int ours, int i)
{
    if (ours) snprintf(out, room, "%s/screen-off/%s", app_dir, script_files[i]);
    else snprintf(out, room, "%s/%s", at(DEVICE), script_files[i]);
}

static int script_add(void)
{
    char from[1200], to[1200];
    mkdir(at(DEVICES), 0755);
    mkdir(at(DEVICE), 0755);
    for (int i = 0; i < SCRIPT_FILES; i++) {
        size_t n;
        script_path(from, sizeof from, 1, i);
        script_path(to, sizeof to, 0, i);
        char *s = read_file(from, &n);
        int bad = !s || replace_file(to, s, n, NULL);
        free(s);
        if (bad) return -1;
    }
    unlink(at(DEVICE "/screenOff.ini.off"));    /* from an older version */
    return rule_write(at(RULE_DIR0), at(RULE_DIR), at(RULE_FILE));
}

/* Removes only what script_add made. */
static int script_remove(void)
{
    char path[1200];
    int bad = 0;
    for (int i = SCRIPT_FILES - 1; i >= 0; i--) {
        script_path(path, sizeof path, 0, i);
        if (unlink(path) && errno != ENOENT) bad = 1;
    }
    unlink(at(DEVICE "/screenOff.ini.off"));
    rmdir(at(DEVICE));
    if (unlink(at(RULE_FILE)) && errno != ENOENT) bad = 1;
    return bad ? -1 : 0;
}

/* For --uninstall: everything that Blackout made outside its own folder. The backup holds the user's MPC
 * passwords, so it must not stay behind. MPC.settings itself, with the chosen times, is not touched. */
static int remove_all(void)
{
    static const char *const files[] = { BACKUP, SETTINGS ".blackout-new", UI_LOG, UI_LOCK };
    int bad = script_remove();
    for (size_t i = 0; i < sizeof files / sizeof files[0]; i++)
        if (unlink(at(files[i])) && errno != ENOENT) bad = -1;
    return bad;
}

/* NULL when all is good, else what is wrong. */
static const char *config_read(Config *c)
{
    size_t n;
    c->on = exists(at(DEVICE "/screenOff.ini"));
    c->installed = 1;
    for (int i = 0; i < SCRIPT_FILES; i++) {
        char path[1200];
        script_path(path, sizeof path, 1, i);
        if (!exists(path)) c->installed = 0;
    }
    c->wall = c->batt = -1;
    c->scripts = 0;
    char *s = read_file(at(SETTINGS), &n);
    if (!s) return "The MPC settings file cannot be read.";
    c->wall = get_value(s, KEY_WALL);
    c->batt = get_value(s, KEY_BATT);
    c->scripts = get_value(s, KEY_UCS) == 1;
    free(s);
    return NULL;
}

/* The one error after which something did change. The page compares the pointer. */
static const char err_partly[] = "Only a part was saved. Open Blackout again and check it.";

/* Changes only what is different. NULL when all is good, else what is wrong.
 * If turning on or off fails, it puts the old state back, so an error means "nothing changed". */
static const char *config_write(const Config *old, const Config *new)
{
    char *before = NULL;        /* the old settings file, if we changed it */
    size_t before_size = 0;
    struct stat st;
    if (new->wall != old->wall || new->batt != old->batt) {
        size_t n;
        char backup[1100];
        const char *path = at(SETTINGS);
        if (lstat(path, &st) || !S_ISREG(st.st_mode)) return "The MPC settings file is not a normal file.";
        char *s = read_file(path, &n), *a = NULL, *b = NULL;
        const char *err = "The MPC settings file has an unknown format.";
        if (s && strlen(s) == n && strstr(s, "</PROPERTIES>")) {
            a = new->wall != old->wall ? set_value(s, KEY_WALL, new->wall) : strdup(s);
            b = a && new->batt != old->batt ? set_value(a, KEY_BATT, new->batt) : a ? strdup(a) : NULL;
        }
        if (b && get_value(b, KEY_WALL) == new->wall && get_value(b, KEY_BATT) == new->batt) {
            snprintf(backup, sizeof backup, "%s.blackout-backup", path);
            if (replace_file(backup, s, n, &st)) err = "The backup of the MPC settings failed.";
            else if (replace_file(path, b, strlen(b), &st)) err = "The MPC settings file cannot be written.";
            else err = NULL;
        }
        free(a); free(b);
        if (err) { free(s); return err; }
        before = s;
        before_size = n;
    }
    const char *err = NULL;
    if (new->installed && new->on && script_add()) err = "Blackout cannot be turned on.";
    else if (!new->on && script_remove()) err = "Blackout cannot be turned off.";
    if (err) {
        int bad = old->on != new->on && (old->on ? script_add() : script_remove());
        if (before && replace_file(at(SETTINGS), before, before_size, &st)) bad = 1;
        if (bad) err = err_partly;
    }
    free(before);
    sync();
    return err;
}
#endif
