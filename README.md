# Blackout

<p align="center">
  <img src="docs/screenshot-main.png" width="640" alt="The Blackout page: an on/off switch, the idle time for wall power and battery, and the Cancel and Save buttons">
  <br>
  <img src="docs/screenshot-closing.png" width="640" alt="The closing screen: the electric tapioca banner and the text Saved. Starting MPC...">
</p>

Turns the screen of the Akai MPC Live III fully off when it is idle. The MPC itself only dims it.
Needs MPC OS 3.11.

- **Blackout** is a launcher: a tile in the mode menu that opens a settings page.
- When you turn it on, it puts a small controller script in `MPC Documents/Devices/Screen Off`. MPC loads
  it at start-up. It adds one udev rule: when MPC dims the screen, the rule sets the backlight to 0.
  MPC wakes the screen as usual.
- When you turn it off, it removes the script and the rule again.

**Save your project before you open Blackout.** The page needs the whole screen, so the MPC app stops
without a question, and unsaved changes are lost. The MPC app starts again when the page closes.

## Set up the MPC

In Preferences > Enhancements, turn on **Enable Enhancements**, **Launchers** and
**Unverified Controller Scripts**.

After a crash, MPC can turn the enhancements off. If the screen only dims again, look there first.

## Install from the zip

1. Copy the folder `blackout` to `Launchers` inside `MPC Documents` on the MPC's internal drive.
2. Open the mode menu, go past the last page and press **Blackout**.
3. Turn it on, choose the times and press **Save**.

To remove it, run `uninstall.sh` in that folder on the MPC (over SSH), then delete the folder `blackout`.
Without SSH: turn it off, press **Save**, and then delete the folder. In that case, only the settings backup
(see below) stays on the MPC.

## Build and install (macOS, podman)

The installer needs SSH (Developer Mode).

    ./build.sh
    ./install.sh
    ./install.sh uninstall      # removes the launcher and the start-up script
    ./package.sh                # makes the zip for a release

## The page

| Control | What it does |
|---|---|
| Turn the screen off when idle | On: black. Off: MPC only dims, as Akai made it. |
| Wall power, Battery | Minutes until the screen turns off. These are MPC's own dimming times. |
| Save | Changes the settings, then starts MPC. |
| Cancel | Changes nothing, then starts MPC. This also happens after 120 seconds without a touch. |

The times are the same as in MPC's own menu. Other times do not work: MPC sets them to Never when
you open that menu.

Save changes two values in `/data/Settings/MPC/MPC.settings`. The file from before the last change is
`MPC.settings.blackout-backup` in the same folder. It holds the same private data as the original.

## If the MPC app does not come back

    ssh root@mpc-live-iii.local 'systemctl stop blackout-ui; systemctl start acvs'

If that shows a display error:

    ssh root@mpc-live-iii.local 'az0x-splashctl drop-display; systemctl reset-failed acvs; systemctl start acvs'

To put the old MPC settings back:

    ssh root@mpc-live-iii.local 'systemctl stop acvs; cd /data/Settings/MPC && cp MPC.settings.blackout-backup MPC.settings; sync; systemctl start acvs'

Without SSH: hold the power button until the MPC turns off, then turn it on.

Logs:

    ssh root@mpc-live-iii.local 'cat /run/blackout-ui.log; journalctl -b | grep screen-off'

## What Blackout changes outside its own folder

| Path | What | Turned off | Uninstalled |
|---|---|---|---|
| `/nvme/MPC Documents/Devices/Screen Off/` | the start-up script | removed | removed |
| `/run/udev/rules.d/99-mpc-screen-off.rules` | the udev rule (in memory) | removed | removed |
| `/data/Settings/MPC/MPC.settings` | MPC's two dimming times | stay as you set them | stay as you set them |
| `/data/Settings/MPC/MPC.settings.blackout-backup` | the settings from before the last change | stays | removed |
| `/run/blackout-ui.log`, `/run/blackout-ui.lock` | the log and a lock (in memory) | stay until a restart | removed |

It runs as root, as all launchers do, and stops the MPC app while its page is open. It uses no network.

## Files

| Path | What |
|---|---|
| `src/blackout.c` | the page: screen, touch, drawing |
| `src/config.h` | reads and changes the settings |
| `src/rule.h` | the udev rule |
| `screen-off/` | the start-up script and its helper |
| `launcher/` | `launcher.json`, `launch.sh` and the tile for the mode menu, and `uninstall.sh` |
| `tests/` | run by `build.sh` |
| `assets/` | Titillium Web fonts (SIL Open Font License, see `OFL-TitilliumWeb.txt`) |
| `assets/logo-*.png` | cropped, smaller copies of the electric tapioca banner in the same folder |
| `vendor/stb_*.h` | font drawing and PNG reading by Sean Barrett (public domain or MIT) |

Hardware facts (screen direction, touch range) come from
[open-mpc/mpc-custom-apps](https://github.com/open-mpc/mpc-custom-apps).

## Licence

Copyright (C) 2026 Xander Soldaat (electric tapioca)

Blackout is free software: you can share it and change it under the GNU General Public License,
version 3 or (at your option) any later version. It comes without any warranty. See `LICENSE`.

These parts have their own terms:

| Part | Terms |
|---|---|
| The name and banner "electric tapioca" (`assets/electric-tapioca-*.png`, `assets/logo-*.png`) | **All rights reserved**, not under the GPL. You may share complete, unchanged copies free of charge. See `LICENSE-banner.txt`. Blackout also works without these files. |
| `assets/TitilliumWeb-*.ttf` | SIL Open Font License, see `assets/OFL-TitilliumWeb.txt` |
| `vendor/stb_*.h` | public domain or MIT, see the end of each file |

Blackout is not made or supported by Akai Professional or inMusic. Use it at your own risk.
