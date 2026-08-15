#!/usr/bin/env bash
# audition_channels.sh
#
# Isolates and plays, one at a time, every MIDI channel actually used in a
# style (step 3 of docs/midi_arranger/sty_conversion_workflow.md). Press
# Ctrl+C during playback to skip to the next channel; the loop itself is
# protected from that same Ctrl+C via `trap` (see the workflow doc for why
# that matters).
#
# Usage:
#   scripts/audition_channels.sh <sortie.csv> <full.mid> <soundfont.sf2>
set -euo pipefail

if [ $# -ne 3 ]; then
    echo "Usage: $0 <sortie.csv> <full.mid> <soundfont.sf2>" >&2
    exit 1
fi

CSV_FILE="$1"
FULL_MID="$2"
SOUNDFONT="$3"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

CHANNELS="$(grep "_c," "$CSV_FILE" | awk -F', ' '{print $4}' | sort -n -u)"
if [ -z "$CHANNELS" ]; then
    echo "No channel-carrying events found in $CSV_FILE -- nothing to audition." >&2
    exit 1
fi

echo "Channels found: $(echo "$CHANNELS" | tr '\n' ' ')"

trap '' INT   # Ctrl+C interrupts only fluidsynth below, not this whole loop
for ch in $CHANNELS; do
    isolated="$TMP_DIR/channel_${ch}.mid"
    python3 "$SCRIPT_DIR/isolate_channel.py" "$FULL_MID" "$isolated" --channel "$ch"
    echo "=== Channel $ch — Ctrl+C to move to the next one ==="
    fluidsynth -a alsa -m alsa_seq "$SOUNDFONT" "$isolated"
done
trap - INT   # restore normal Ctrl+C behavior afterwards

echo "Done auditioning all channels."
