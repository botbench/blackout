-- SPDX-License-Identifier: GPL-3.0-or-later
-- Copyright (C) 2026 Xander Soldaat (electric tapioca)
-- Screen off for the MPC Live III. Runs when MPC starts and writes one udev rule.
-- The rule changes the screensaver brightness (1 to 4) to 0. The Blackout page turns it on and off.
--
-- The helper (.so) does the work, because Lua on the MPC cannot write files:
-- io and os are removed, and mpc.filesystem.Write is nil (tested on a Live III, 24 Dec 2026).
-- The folder /run/udev/rules.d also does not exist at start-up. The helper creates it.
screenOff = screenOff or {}

local function say(m) print("[screen-off] " .. m) end

local function install()
    local dir = debug.getinfo(1, "S").source:match("^@(.*/)")
    if not dir then error("script folder not known") end
    local fn, err = package.loadlib(dir .. "screenoff_helper.so", "screenoff_install")
    if not fn then error(err) end
    fn()
end

local ok, err = pcall(install)
say(ok and "helper called" or ("FAILED: " .. tostring(err)))

function screenOff.OnLoad() end
function screenOff.OnUnload() end
function screenOff.HandleMIDINoteOn() end
function screenOff.HandleMIDINoteOff() end
function screenOff.HandleMIDICC() end
function screenOff.HandleMIDISysex() end
function screenOff.HandleTimer() end
