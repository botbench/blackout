#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Xander Soldaat (electric tapioca)
# Packs dist/launcher/blackout into the zip for a GitHub release and the Open MPC catalogue.
# Run ./build.sh first. The version number is in the file VERSION.
set -eu
cd "$(dirname "$0")"
VERSION=$(cat VERSION)
ZIP="$PWD/dist/blackout-$VERSION-mpc-aarch64.zip"

[ -x dist/launcher/blackout/blackout ] && [ "$(cat dist/launcher/blackout/VERSION)" = "$VERSION" ] ||
    { echo "Run ./build.sh first."; exit 1; }
[ ! -e "$ZIP" ] || { echo "STOP: $ZIP exists. Change VERSION, or delete the zip."; exit 1; }

# One folder, no macOS files.
(cd dist/launcher && zip -q -X -r "$ZIP" blackout -x '*/.*')
unzip -l "$ZIP"
shasum -a 256 "$ZIP"
