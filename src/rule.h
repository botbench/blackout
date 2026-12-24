/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Xander Soldaat (electric tapioca) */
/* The udev rule that turns the screen off. Used by the page and by the start-up helper.
 *
 * The MPC dims its screen by writing 3 to the backlight. Its normal levels are 6, 11, 19 and 29,
 * so 1 to 4 always means "screensaver". udev sees the change and writes 0. udev reads new and
 * removed rules by itself. */
#ifndef BLACKOUT_RULE_H
#define BLACKOUT_RULE_H
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#define RULE_DIR0 "/run/udev"
#define RULE_DIR  "/run/udev/rules.d"
#define RULE_FILE "/run/udev/rules.d/99-mpc-screen-off.rules"
static const char rule_text[] =
    "ACTION==\"change\", SUBSYSTEM==\"backlight\", KERNEL==\"backlight-0\", "
    "ATTR{brightness}==\"1|2|3|4\", ATTR{brightness}=\"0\"\n";

static int rule_write(const char *dir0, const char *dir, const char *file)
{
    mkdir(dir0, 0755);
    mkdir(dir, 0755);
    int fd = open(file, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) return -1;
    ssize_t n = write(fd, rule_text, sizeof rule_text - 1);
    close(fd);
    if (n == (ssize_t)(sizeof rule_text - 1)) return 0;
    unlink(file);
    return -1;
}
#endif
