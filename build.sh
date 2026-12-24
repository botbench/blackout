#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Xander Soldaat (electric tapioca)
# Builds the launcher folder dist/launcher/blackout with podman, and runs the tests.
set -eu
cd "$(dirname "$0")"
OUT=dist/launcher/blackout

podman build --platform linux/arm64 -t blackout-build -f Containerfile .

mkdir -p $OUT/screen-off
podman run --rm --platform linux/arm64 -v "$PWD:/work" blackout-build sh -ec '
    F="-std=gnu11 -O2 -Wall -Wextra -I/usr/include/libdrm -Ivendor -Isrc"
    gcc $F -Wno-format-truncation -o /tmp/tests tests/test_blackout.c -ldrm -lm
    /tmp/tests
    gcc $F -s -o '$OUT'/blackout src/blackout.c -ldrm -lm
    gcc $F -s -shared -fPIC -o '$OUT'/screen-off/screenoff_helper.so screen-off/screenoff_helper.c
'
cp launcher/launcher.json launcher/launch.sh launcher/uninstall.sh launcher/button.png $OUT/
cp assets/TitilliumWeb-SemiBold.ttf assets/TitilliumWeb-Regular.ttf assets/OFL-TitilliumWeb.txt $OUT/
cp LICENSE LICENSE-banner.txt README.md VERSION $OUT/
cp screen-off/screenOff.lua screen-off/screenOff.ini $OUT/screen-off/
# The banner is optional, see LICENSE-banner.txt.
for f in logo-small.png logo-large.png; do
    [ ! -f "assets/$f" ] || cp "assets/$f" $OUT/
done

# Same start-up check that launch.sh does on the MPC. It does not need a screen.
podman run --rm --platform linux/arm64 -v "$PWD:/work" blackout-build $OUT/blackout --self-test

# Podman on macOS can keep the container's file permissions separate from the real ones,
# so set them here, on the Mac side.
chmod 644 $OUT/*.* $OUT/LICENSE $OUT/VERSION $OUT/screen-off/*
chmod 755 $OUT/blackout $OUT/*.sh
echo "Built: $OUT ($(cat VERSION))"
