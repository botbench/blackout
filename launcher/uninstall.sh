#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Xander Soldaat (electric tapioca)
# Undoes what Blackout made outside its own folder: the start-up script in "Devices" and the udev rule.
# Run it before you delete this folder. The Open MPC Plugin Manager does that by itself.
exec "$(dirname "$0")/blackout" --uninstall
