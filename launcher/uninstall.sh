#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Xander Soldaat (electric tapioca)
# Removes what Blackout made outside its own folder: the start-up script in "Devices", the udev rule,
# the backup of MPC.settings and the log. The dimming times stay as the user chose them.
# Run it before you delete this folder. The Open MPC Plugin Manager does that by itself.
exec "$(dirname "$0")/blackout" --uninstall
