#!/bin/sh
# Copies Blackout to the MPC, or removes it.
#   ./install.sh              install or update; keeps your on/off choice
#   ./install.sh uninstall    remove the launcher and the start-up script
# Another host name: MPC=192.168.1.50 ./install.sh
set -eu
cd "$(dirname "$0")"
MPC=${MPC:-mpc-live-iii.local}

if [ "${1:-}" = uninstall ]; then
    ssh "root@$MPC" 'sh -s uninstall' < install-on-mpc.sh
    exit 0
fi

[ -x dist/Blackout/blackout ] && [ -f "dist/Screen Off/screenoff_helper.so" ] && [ -f dist/setup/install-on-mpc.sh ] ||
    { echo "Run ./build.sh first."; exit 1; }

# One archive, without macOS metadata files. /run is in memory, so a restart clears the copy there.
COPYFILE_DISABLE=1 tar --format ustar -cf - -C dist Blackout "Screen Off" setup | ssh "root@$MPC" '
    set -e
    mkdir -p /run/blackout-install
    tar -xof - -C /run/blackout-install
    sh /run/blackout-install/setup/install-on-mpc.sh install
'
