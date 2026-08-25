#!/bin/bash
# stopb3
#
# Properly stops all components started by runb3, in reverse order of
# their dependencies, with an escalation towards SIGKILL for any process
# which does not stop by itself before maximum allowed time elapses.
#
# This script has to be copied to /usr/local/bin on the Raspberry PI.
#
set -u

export HOME="/home/pi"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$SCRIPT_DIR/b3_lib.sh"

log "=== stopb3: stopping ==="

status=0

kill_and_wait "BackupBandNoGui"        5 -x "BackupBandNoGui"  || status=1
kill_and_wait "bb_chord_bridge"        5 -x "bb_chord_bridge"  || status=1
kill_and_wait "FluidSynth"             5 -x "fluidsynth"      || status=1
kill_and_wait "setBfree"               5 -x "setBfree"     || status=1
kill_and_wait "ttymidi"                5 -x "ttymidi"       || status=1

# The dashboard is filtered out by its command line (-f), not by its process
# name (-x "python") : on this system the binary can be named "python" or
# "python3" depending on the environment, and a -x "python" could kill any
# OTHER Python process running on the Raspberry Pi.
kill_and_wait "Python dashboard" 5 -f "b3_up_gui.py"  || status=1

if [ "$status" -eq 0 ]; then
    log "=== stopb3: everything was stopped successfully ==="
else
    log "=== stopb3: completed with at least one failure (see above) ==="
fi
