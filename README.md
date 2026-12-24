# Blackout

Turns the screen of the Akai MPC Live III fully off when it is idle. The MPC itself only dims it.
Needs MPC OS 3.11.

- **Screen Off**: a small controller script that MPC loads at start-up. It adds one udev rule:
  when MPC dims the screen, the rule sets the backlight to 0. MPC wakes the screen as usual.
- **Blackout**: a launcher in the mode menu with a settings page.

**Save your project before you open Blackout.** The page needs the whole screen, so the MPC app stops
without a question, and unsaved changes are lost. The MPC app starts again when the page closes.

## Set up the MPC

In Preferences > Enhancements, turn on **Enable Enhancements**, **Launchers** and
**Unverified Controller Scripts**. The installer also needs SSH (Developer Mode).

After a crash, MPC can turn the enhancements off. If the screen only dims again, look there first.

## Build and install (macOS, podman)

    ./build.sh
    ./install.sh
    ./install.sh uninstall      # removes the launcher and the start-up script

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

## Files

| Path | What |
|---|---|
| `src/blackout.c` | the page: screen, touch, drawing |
| `src/config.h` | reads and changes the settings |
| `src/rule.h` | the udev rule |
| `screen-off/` | the start-up script and its helper |
| `launcher/` | what the mode menu reads: `launcher.json`, `launch.sh`, the tile |
| `tests/` | run by `build.sh` |
| `assets/` | Titillium Web fonts (SIL Open Font License, see `OFL-TitilliumWeb.txt`) |
| `assets/logo-*.png` | cropped, smaller copies of the electric tapioca banner in the same folder |
| `vendor/stb_*.h` | font drawing and PNG reading by Sean Barrett (public domain or MIT) |

Hardware facts (screen direction, touch range) come from
[open-mpc/mpc-custom-apps](https://github.com/open-mpc/mpc-custom-apps).
