#!/bin/sh
# Builds everything into dist/ with podman, and runs the tests.
set -eu
cd "$(dirname "$0")"

podman build --platform linux/arm64 -t blackout-build -f Containerfile .

mkdir -p "dist/Blackout" "dist/Screen Off" "dist/setup"
podman run --rm --platform linux/arm64 -v "$PWD:/work" blackout-build sh -ec '
    F="-std=gnu11 -O2 -Wall -Wextra -I/usr/include/libdrm -Ivendor -Isrc"
    gcc $F -Wno-format-truncation -o /tmp/tests tests/test_blackout.c -ldrm -lm
    /tmp/tests
    gcc $F -o dist/Blackout/blackout src/blackout.c -ldrm -lm
    gcc $F -s -shared -fPIC -o "dist/Screen Off/screenoff_helper.so" screen-off/screenoff_helper.c
'
cp launcher/launcher.json launcher/launch.sh launcher/button.png dist/Blackout/
cp assets/TitilliumWeb-SemiBold.ttf assets/TitilliumWeb-Regular.ttf assets/OFL-TitilliumWeb.txt \
   assets/logo-small.png assets/logo-large.png dist/Blackout/
cp screen-off/screenOff.lua screen-off/screenOff.ini "dist/Screen Off/"
cp install-on-mpc.sh dist/setup/

# Same start-up check that launch.sh does on the MPC. It does not need a screen.
podman run --rm --platform linux/arm64 -v "$PWD:/work" blackout-build dist/Blackout/blackout --self-test

# Podman on macOS can keep the container's file permissions separate from the real ones,
# so set them here, on the Mac side.
chmod 644 dist/*/*
chmod 755 dist/Blackout/blackout
echo "Built: dist/"
