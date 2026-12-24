#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Xander Soldaat (electric tapioca)
# Copies Blackout to the MPC, or removes it.
#   ./install.sh              install or update; keeps your on/off choice
#   ./install.sh uninstall    remove the launcher and the start-up script
# Another host name: MPC=192.168.1.50 ./install.sh
set -eu
cd "$(dirname "$0")"
MPC=${MPC:-mpc-live-iii.local}

if [ "${1:-}" = uninstall ]; then
    ssh "root@$MPC" 'sh -s' <<'EOF'
if systemctl is-active --quiet blackout-ui.service; then
    echo "STOP: Blackout is open on the MPC. Close it first."; exit 1
fi
cd "/nvme/MPC Documents/Launchers/blackout" || { echo "Blackout is not installed."; exit 1; }
sh ./uninstall.sh || exit 1
# Only the files that build.sh made, by name.
rm -f screen-off/screenOff.ini screen-off/screenOff.lua screen-off/screenoff_helper.so
rm -f blackout launch.sh uninstall.sh launcher.json button.png README.md VERSION \
      TitilliumWeb-Regular.ttf TitilliumWeb-SemiBold.ttf OFL-TitilliumWeb.txt \
      logo-small.png logo-large.png LICENSE LICENSE-banner.txt
rm -f /run/blackout-ui.log /run/blackout-ui.lock
cd ..
rmdir blackout/screen-off blackout 2>/dev/null
sync
left=0
for f in "$PWD/blackout" "/nvme/MPC Documents/Devices/Screen Off" /run/udev/rules.d/99-mpc-screen-off.rules; do
    [ ! -e "$f" ] || { echo "Still there: $f"; left=1; }
done
[ $left = 1 ] || echo "Removed. Nothing of Blackout is left."
echo "The dimming times in Preferences stay as they are."
B=/data/Settings/MPC/MPC.settings.blackout-backup
[ ! -f $B ] || echo "The backup of your MPC settings is still in $B. It contains your MPC passwords."
exit $left
EOF
    exit 0
fi

[ -x dist/launcher/blackout/blackout ] || { echo "Run ./build.sh first."; exit 1; }

# One archive, without macOS metadata files.
COPYFILE_DISABLE=1 tar --format ustar -cf - -C dist/launcher blackout | ssh "root@$MPC" '
    set -e
    if systemctl is-active --quiet blackout-ui.service; then
        echo "STOP: Blackout is open on the MPC. Close it first."; exit 1
    fi
    [ -d "/nvme/MPC Documents" ] || { echo "STOP: /nvme/MPC Documents not found"; exit 1; }
    D="/nvme/MPC Documents/Launchers"
    mkdir -p "$D"
    tar -xof - -C "$D"
    sync
    ls -l "$D/blackout"
    "$D/blackout/blackout" --self-test
    "$D/blackout/blackout" --refresh
'
echo "Installed on $MPC. Open the mode menu and go past the last page."
