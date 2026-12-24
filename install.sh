#!/bin/sh
# Copies dist/Blackout to the MPC, or removes it.
#   ./install.sh              install
#   ./install.sh uninstall    remove
# Another host name: MPC=192.168.1.50 ./install.sh
set -eu
cd "$(dirname "$0")"
MPC=${MPC:-mpc-live-iii.local}

if [ "${1:-}" = uninstall ]; then
    ssh "root@$MPC" 'rm -rf "/nvme/MPC Documents/Launchers/Blackout" && sync && echo "Removed."'
    exit 0
fi

[ -x dist/Blackout/blackout ] || { echo "Run ./build.sh first."; exit 1; }

# No macOS metadata files in the archive.
COPYFILE_DISABLE=1 tar --format ustar -cf - -C dist Blackout | ssh "root@$MPC" '
    set -e
    [ -d "/nvme/MPC Documents" ] || { echo "STOP: /nvme/MPC Documents not found"; exit 1; }
    D="/nvme/MPC Documents/Launchers"
    mkdir -p "$D"
    tar -xof - -C "$D"
    sync
    ls -l "$D/Blackout"
    "$D/Blackout/blackout" --self-test
'
echo "Installed on $MPC. Open the mode menu and go past the last page."
