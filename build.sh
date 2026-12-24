#!/bin/sh
# Builds the launcher folder dist/Blackout with podman.
set -eu
cd "$(dirname "$0")"

podman build --platform linux/arm64 -t blackout-build -f Containerfile .

rm -rf dist/Blackout
mkdir -p dist/Blackout
podman run --rm --platform linux/arm64 -v "$PWD:/work" blackout-build \
    gcc -std=gnu11 -O2 -Wall -Wextra -I/usr/include/libdrm -Ivendor \
        -o dist/Blackout/blackout src/blackout.c -ldrm -lm

cp launcher/launcher.json launcher/launch.sh launcher/button.png dist/Blackout/
cp assets/TitilliumWeb-SemiBold.ttf assets/TitilliumWeb-Regular.ttf assets/OFL-TitilliumWeb.txt dist/Blackout/

# Same start-up check that launch.sh does on the MPC. It does not need a screen.
podman run --rm --platform linux/arm64 -v "$PWD:/work" blackout-build dist/Blackout/blackout --self-test
# Podman on macOS can keep the container's file permissions separate from the real ones,
# so set them here, on the Mac side.
chmod 644 dist/Blackout/*
chmod 755 dist/Blackout/blackout
echo "Built: dist/Blackout"
