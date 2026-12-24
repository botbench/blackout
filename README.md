# Blackout

A launcher for the Akai MPC Live III (MPC OS 3.11). This is the test version: it stops the MPC app,
shows one page with an Exit button, and starts the MPC app again. It changes no settings.

**Save your project first.** The MPC app stops without a question, and unsaved changes are lost.

## Build and install (macOS, podman)

    ./build.sh
    ./install.sh

Then open the mode menu, go past the last page, and press **Blackout**.

## Get the MPC app back

It comes back after Exit, after 60 seconds without a touch, or if the program fails. If not:

    ssh root@mpc-live-iii.local 'systemctl stop blackout-ui; systemctl start acvs'

If that shows a display error:

    ssh root@mpc-live-iii.local 'az0x-splashctl drop-display; systemctl reset-failed acvs; systemctl start acvs'

Without SSH: hold the power button until the MPC turns off, then turn it on. Nothing starts by itself at power-on.

## Log and removal

    ssh root@mpc-live-iii.local 'cat /run/blackout-ui.log'
    ./install.sh uninstall

## Files

| Path | What |
|---|---|
| `src/blackout.c` | the program: screen, touch, drawing |
| `launcher/` | what the MPC reads: `launcher.json`, `launch.sh`, the tile |
| `assets/` | Titillium Web fonts (SIL Open Font License, see `OFL-TitilliumWeb.txt`) |
| `vendor/stb_truetype.h` | font drawing by Sean Barrett (public domain or MIT) |
| `Containerfile`, `build.sh`, `install.sh` | build and install |

Hardware facts (screen direction, touch range) come from
[open-mpc/mpc-custom-apps](https://github.com/open-mpc/mpc-custom-apps).
