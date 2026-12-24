#!/bin/sh
# Runs on the MPC. install.sh on the Mac starts it.
set -eu

case "$(systemctl is-active blackout-ui.service || true)" in
    active|activating|deactivating) echo "STOP: Blackout is open on the MPC. Close it first."; exit 1 ;;
esac

if [ "${1:-}" = uninstall ]; then
    # Only the files that the installer made, by name.
    cd "/nvme/MPC Documents/Launchers/Blackout" 2>/dev/null &&
        rm -f blackout launch.sh launcher.json button.png \
              TitilliumWeb-Regular.ttf TitilliumWeb-SemiBold.ttf OFL-TitilliumWeb.txt logo-small.png logo-large.png
    cd "/nvme/MPC Documents/Devices/Screen Off" 2>/dev/null &&
        rm -f screenOff.ini screenOff.ini.off screenOff.lua screenoff_helper.so
    # The copy that the installer unpacked, and the log. Both are in memory only.
    cd /run/blackout-install/Blackout 2>/dev/null &&
        rm -f blackout launch.sh launcher.json button.png \
              TitilliumWeb-Regular.ttf TitilliumWeb-SemiBold.ttf OFL-TitilliumWeb.txt logo-small.png logo-large.png
    cd "/run/blackout-install/Screen Off" 2>/dev/null &&
        rm -f screenOff.ini screenOff.lua screenoff_helper.so
    cd /
    rm -f /run/blackout-install/setup/install-on-mpc.sh /run/blackout-ui.log /run/blackout-ui.lock
    rm -f /run/udev/rules.d/99-mpc-screen-off.rules
    rmdir "/nvme/MPC Documents/Launchers/Blackout" "/nvme/MPC Documents/Devices/Screen Off" \
          /run/blackout-install/Blackout "/run/blackout-install/Screen Off" \
          /run/blackout-install/setup /run/blackout-install 2>/dev/null || true
    sync

    left=0
    for f in "/nvme/MPC Documents/Launchers/Blackout" "/nvme/MPC Documents/Devices/Screen Off" \
             /run/udev/rules.d/99-mpc-screen-off.rules /run/blackout-install; do
        [ ! -e "$f" ] || { echo "Still there: $f"; left=1; }
    done
    [ $left = 1 ] || echo "Removed. Nothing of Blackout is left."
    echo "The dimming times in Preferences stay as they are."
    B=/data/Settings/MPC/MPC.settings.blackout-backup
    [ ! -f $B ] || echo "The backup of your MPC settings is still in $B. It contains your MPC passwords."
    exit $left
fi

DOCS=${DOCS:-"/nvme/MPC Documents"}
FROM=${FROM:-/run/blackout-install}
APP="$DOCS/Launchers/Blackout"
DEV="$DOCS/Devices/Screen Off"
[ -d "$DOCS" ] || { echo "STOP: folder not found: $DOCS"; exit 1; }

# MPC can have the old file open, so never write into it: make a new file and swap them.
put() {
    cp "$1" "$2.new"
    chmod "$3" "$2.new"
    mv -f "$2.new" "$2"
}

mkdir -p "$APP" "$DEV"
for f in launch.sh launcher.json button.png TitilliumWeb-Regular.ttf TitilliumWeb-SemiBold.ttf OFL-TitilliumWeb.txt logo-small.png logo-large.png; do
    put "$FROM/Blackout/$f" "$APP/$f" 644
done
put "$FROM/Blackout/blackout" "$APP/blackout" 755
put "$FROM/Screen Off/screenoff_helper.so" "$DEV/screenoff_helper.so" 644
put "$FROM/Screen Off/screenOff.lua" "$DEV/screenOff.lua" 644

# Last, because MPC looks for this file. ".off" means that Blackout is turned off.
if [ -f "$DEV/screenOff.ini.off" ] && [ ! -f "$DEV/screenOff.ini" ]; then
    put "$FROM/Screen Off/screenOff.ini" "$DEV/screenOff.ini.off" 644
    state=off
else
    put "$FROM/Screen Off/screenOff.ini" "$DEV/screenOff.ini" 644
    state=on
fi
sync
ls -l "$APP" "$DEV"
"$APP/blackout" --self-test
echo "Installed. Blackout is $state. Open the mode menu and go past the last page."
