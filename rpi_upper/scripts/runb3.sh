#!/bin/bash
# runb3.sh
#
# Startup script for the Hammond B3 organ clone (invoked via rc.local)
#
# Sequence:
# - waits for the Arduino devices to become available,
# - starts ttymidi (serial-to-ALSA MIDI bridge for the motherboard;
#   the PMK25H pedalboard enumerates natively as an ALSA MIDI device
#   through its Arduino Leonardo, so it does not require ttymidi),
# - starts setBfree (the organ emulator),
# - starts qpwgraph (the audio/MIDI patchbay, which remains running),
# - starts the Python B3 clone dashboard, then sends the synchronization byte
#   to the motherboard so it can initialize the drawbars and controls
#   and start its internal tasks.
#
# This script has to be copied to /usr/local/bin on the Raspberry PI.
#
set -u

export HOME="/home/pi"
export DISPLAY=:0

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$SCRIPT_DIR/b3_lib.sh"
: > "$B3_LOG_FILE"

# ---------------------------------------------------------------------------
# Configuration
# ---------------------------------------------------------------------------
B3_HOME="/home/pi/b3_clone"

MB_DEV="/dev/b3_motherboard"
PEDALS_DEV="/dev/b3_pedals"

TTYMIDI_BIN="/usr/local/bin/ttymidi"
ALSA_PORT_NAME="b3_alsa_midi_motherboard"

SETBFREE_BIN="/opt/setBfree/bin/setBfree"

# --- pw-link port patterns (replace qpwgraph) -------------------------------
# These are matched with `grep -F` against the output of `pw-link -o`/`-i`,
# so they only need to be a unique, literal substring of the real port name.
# VERIFY THESE on your Pi before relying on them: run
#   pw-link -o     # lists every available OUTPUT port
#   pw-link -i     # lists every available INPUT port
# and adjust the patterns below to match what you actually see.

# setBfree JACK ports, as bridged into PipeWire via pw-jack.
SETBFREE_MIDI_IN_PATTERN="setBfree:midi_in"
SETBFREE_AUDIO_OUT_L_PATTERN="setBfree:out_left"
SETBFREE_AUDIO_OUT_R_PATTERN="setBfree:out_right"

# Motherboard ALSA MIDI output, created by ttymidi under the name given by
# ALSA_PORT_NAME above -- this one should be reliable since we control the name.
MB_MIDI_OUT_PATTERN="$ALSA_PORT_NAME"

# Pedalboard ALSA MIDI output (Arduino Leonardo, enumerates natively).
# CHANGE "PMK25H" below to whatever `pw-link -o` actually shows for it.
PEDALS_MIDI_OUT_PATTERN="Arduino Leonardo"

# System audio playback (ALSA sink), left/right channels.
# CHANGE these to whatever `pw-link -i` actually shows on your Pi, e.g.
# something like "alsa_output.platform-fe...analog-stereo:playback_FL".
SYSTEM_PLAYBACK_L_PATTERN="platform-soc_107c000000_sound.stereo-fallback:playback_FL"
SYSTEM_PLAYBACK_R_PATTERN="platform-soc_107c000000_sound.stereo-fallback:playback_FR"

DASHBOARD_PYTHON="$B3_HOME/.venv/bin/python"
DASHBOARD_SCRIPT="$B3_HOME/b3_up_gui_pyside.py"

SYNC_BYTE='X'

# Must match HANDSHAKE_ACK_CHANNEL/CONTROLLER/VALUE in b3_common.h on the
# Arduino side exactly -- if you change one side, change the other.
HANDSHAKE_ACK_CHANNEL=15
HANDSHAKE_ACK_CONTROLLER=102
HANDSHAKE_ACK_VALUE=127
HANDSHAKE_TIMEOUT_S=5

log "=== runb3: startup ==="

# ---------------------------------------------------------------------------
# Wait for Arduino boards presence
# ---------------------------------------------------------------------------
wait_for_condition "the $MB_DEV peripheral" 50 0.2 device_exists "$MB_DEV" || exit 1
log "$MB_DEV : OK"

wait_for_condition "the $PEDALS_DEV peripheral" 50 0.2 device_exists "$PEDALS_DEV" || exit 1
log "$PEDALS_DEV : OK"

# Permissions on /dev/b3_* are expected from an udev rule (GROUP="dialout", MODE="0660").
# We check and log a warning if the rule does not exist, or if the current user is not
# a member of the dialout group.
for dev in "$MB_DEV" "$PEDALS_DEV"; do
    if [ ! -r "$dev" ] || [ ! -w "$dev" ]; then
        log "WARNING: missing permissions on $dev -- check the udev rule (GROUP=dialout, MODE=0660) and that the current user belongs to the dialout group."
    fi
done

# ---------------------------------------------------------------------------
# ttymidi : serial link bridge <-> Arduino Due mother board MIDI ALSA port
# ---------------------------------------------------------------------------
"$TTYMIDI_BIN" -s "$MB_DEV" -n "$ALSA_PORT_NAME" -v &
TTYMIDI_PID=$!

if ! wait_for_condition "the ALSA $ALSA_PORT_NAME port (ttymidi)" 50 0.2 alsa_port_exists "$ALSA_PORT_NAME"; then
    if process_alive "$TTYMIDI_PID"; then
        log "ERROR: ttymidi (PID $TTYMIDI_PID) is running but did not create the expected ALSA port."
    else
        log "ERROR: ttymidi stopped prematurely."
    fi
    exit 1
fi
log "ttymidi : OK ($ALSA_PORT_NAME ALSA port)"

# ---------------------------------------------------------------------------
# setBfree : the organ emulator
# ---------------------------------------------------------------------------
/usr/bin/pw-jack "$SETBFREE_BIN" &
SETBFREE_PID=$!

wait_for_condition "pw-jack setBfree (PID $SETBFREE_PID)" 25 0.2 process_alive "$SETBFREE_PID" || exit 1
log "pw-jack setBfree : OK (PID $SETBFREE_PID)"


# ---------------------------------------------------------------------------
# PipeWire connections : Arduino <-> setBfree <-> system audio (pw-link)
# ---------------------------------------------------------------------------
wait_for_condition "the setBfree MIDI input port" 50 0.2 \
    pw_input_port_exists "$SETBFREE_MIDI_IN_PATTERN" || {
    log "ERROR: setBfree MIDI input port not found (pattern: $SETBFREE_MIDI_IN_PATTERN)."
    exit 1
}
SETBFREE_MIDI_IN="$(pw_resolve_input_port "$SETBFREE_MIDI_IN_PATTERN")"

wait_for_condition "the setBfree audio output (L)" 50 0.2 \
    pw_output_port_exists "$SETBFREE_AUDIO_OUT_L_PATTERN" || {
    log "ERROR: setBfree audio output (L) not found (pattern: $SETBFREE_AUDIO_OUT_L_PATTERN)."
    exit 1
}
SETBFREE_OUT_L="$(pw_resolve_output_port "$SETBFREE_AUDIO_OUT_L_PATTERN")"

wait_for_condition "the setBfree audio output (R)" 50 0.2 \
    pw_output_port_exists "$SETBFREE_AUDIO_OUT_R_PATTERN" || {
    log "ERROR: setBfree audio output (R) not found (pattern: $SETBFREE_AUDIO_OUT_R_PATTERN)."
    exit 1
}
SETBFREE_OUT_R="$(pw_resolve_output_port "$SETBFREE_AUDIO_OUT_R_PATTERN")"

wait_for_condition "the motherboard ALSA MIDI output port" 150 0.2 \
    pw_output_port_exists "$MB_MIDI_OUT_PATTERN" || {
    log "ERROR: motherboard MIDI port not found (pattern: $MB_MIDI_OUT_PATTERN)."
    exit 1
}
MB_MIDI_OUT="$(pw_resolve_output_port "$MB_MIDI_OUT_PATTERN")"

wait_for_condition "the pedalboard ALSA MIDI output port" 50 0.2 \
    pw_output_port_exists "$PEDALS_MIDI_OUT_PATTERN" || {
    log "ERROR: pedalboard MIDI port not found (pattern: $PEDALS_MIDI_OUT_PATTERN)."
    exit 1
}
PEDALS_MIDI_OUT="$(pw_resolve_output_port "$PEDALS_MIDI_OUT_PATTERN")"

wait_for_condition "the system playback port (L)" 50 0.2 \
    pw_input_port_exists "$SYSTEM_PLAYBACK_L_PATTERN" || {
    log "ERROR: system playback port (L) not found (pattern: $SYSTEM_PLAYBACK_L_PATTERN)."
    exit 1
}
SYSTEM_PLAYBACK_L="$(pw_resolve_input_port "$SYSTEM_PLAYBACK_L_PATTERN")"

wait_for_condition "the system playback port (R)" 50 0.2 \
    pw_input_port_exists "$SYSTEM_PLAYBACK_R_PATTERN" || {
    log "ERROR: system playback port (R) not found (pattern: $SYSTEM_PLAYBACK_R_PATTERN)."
    exit 1
}
SYSTEM_PLAYBACK_R="$(pw_resolve_input_port "$SYSTEM_PLAYBACK_R_PATTERN")"

pw_connect "$MB_MIDI_OUT" "$SETBFREE_MIDI_IN" "motherboard -> setBfree MIDI" || exit 1
pw_connect "$PEDALS_MIDI_OUT" "$SETBFREE_MIDI_IN" "pedalboard -> setBfree MIDI" || exit 1
pw_connect "$SETBFREE_OUT_L" "$SYSTEM_PLAYBACK_L" "setBfree -> system audio (L)" || exit 1
pw_connect "$SETBFREE_OUT_R" "$SYSTEM_PLAYBACK_R" "setBfree -> system audio (R)" || exit 1

log "pw-link connections : OK"

# ---------------------------------------------------------------------------
# Raspberry PI Python dashboard (needs the X server -- customtkinter GUI)
# ---------------------------------------------------------------------------
if [ -n "${DISPLAY:-}" ]; then
    wait_for_condition "($DISPLAY) X server" 150 0.2 xserver_ready || \
        log "WARNING: the X server did not reply within 30s, we try to launch the dashboard anyway."
fi

"$DASHBOARD_PYTHON" "$DASHBOARD_SCRIPT" &
DASHBOARD_PID=$!

wait_for_condition "Python dashboard (PID $DASHBOARD_PID)" 25 0.2 process_alive "$DASHBOARD_PID" || exit 1
log "Python dashboard : OK (PID $DASHBOARD_PID)"

# ---------------------------------------------------------------------------
# Initialisation of drawbars and controls : the sync byte expected by the
# Arduino firmware is sent.
# ---------------------------------------------------------------------------

# Wait for the firmware's handshake acknowledgment (a Control Change MIDI
# message, see send_handshake_ack() in b3_common.h/.cpp) : this confirms
# the drawbars/controls initial-state dump has actually been transmitted,
if ! wait_for_handshake_ack "$ALSA_PORT_NAME" "$HANDSHAKE_ACK_CHANNEL" "$HANDSHAKE_ACK_CONTROLLER" "$HANDSHAKE_ACK_VALUE" "$HANDSHAKE_TIMEOUT_S" "$MB_DEV" "$SYNC_BYTE"; then
    log "ERROR: no acknowledgement received from Arduino firmware after ${HANDSHAKE_TIMEOUT_S}s -- check the firmware did receive the sync byte and that HANDSHAKE_ACK_* matches between runb3 and b3_common.h."
    exit 1
fi

log "Drawbars and controls initialized (acknowledgement received from firmware)."

log "=== runb3: completed successfully ==="
exit 0
