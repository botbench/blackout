/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Xander Soldaat (electric tapioca) */
/* Called one time by screenOff.lua when MPC starts. Writes the udev rule and ends.
 * It starts no process and does not use the Lua state. */
#include "rule.h"
int screenoff_install(void *L)
{
    (void)L;
    rule_write(RULE_DIR0, RULE_DIR, RULE_FILE);
    return 0;
}
