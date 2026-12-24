#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Xander Soldaat (electric tapioca)
# Started by MPC when the Blackout tile is pressed.
#
# The program runs in its own systemd unit. systemd stops MPC before it and starts MPC after it,
# also if the program fails, crashes or takes too long.
dir="${AZ0X_SCRIPT_SRCDIR:-$(pwd)}"
UNIT=blackout-ui
LOG=/run/blackout-ui.log
SECONDS_MAX=120         # the program ends itself after this time without a touch
MIN_UP=15               # seconds that MPC must run before we stop it

# A second press while it already starts or runs.
exec 9>/run/blackout-ui.lock
flock -n 9 || exit 0
case "$(systemctl is-active $UNIT.service)" in active|activating|deactivating) exit 0 ;; esac

: > $LOG
say() { echo "$(date '+%H:%M:%S') launch: $*" >> $LOG; }

# Check that the program can run, while MPC is still there.
"$dir/blackout" --self-test >> $LOG 2>&1 || { say "self-test failed, MPC keeps running"; exit 1; }

# Do not stop MPC in its first seconds: that can look like a crash.
start=$(systemctl show acvs -p ActiveEnterTimestampMonotonic | sed 's/.*=//')
up=$(cut -d. -f1 /proc/uptime)
case "$start" in ''|*[!0-9]*) ;; *)
    age=$((up - start / 1000000))
    [ "$age" -ge 0 ] && [ "$age" -lt "$MIN_UP" ] && sleep $((MIN_UP - age)) ;;
esac

sync
systemctl reset-failed $UNIT.service 2>/dev/null
say "starting"
systemd-run --unit=$UNIT --collect --quiet \
    --working-directory="$dir" \
    --property=ExecStartPre="/bin/systemctl stop acvs.service" \
    --property=ExecStopPost="/bin/systemctl start acvs.service" \
    --property=ExecStopPost="-\"$dir/blackout\" --wake" \
    --property=RuntimeMaxSec=1800 \
    --property=TimeoutStopSec=5 \
    --property=StandardOutput=append:$LOG \
    --property=StandardError=append:$LOG \
    "$dir/blackout" --seconds $SECONDS_MAX 2>> $LOG || say "systemd-run failed"
