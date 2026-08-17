#!/usr/bin/env python3
"""
scaffold_instruments.py

Generates a starting instruments.json skeleton (see step 4 of
docs/midi_arranger/sty_conversion_workflow.md) from the channels actually
used in a converted style — one placeholder entry per channel, with
reasonable per-field defaults, to save typing the JSON structure by hand.

This does NOT replace step 3's listening pass. Which channel is which
instrument can only be determined by ear — this script only pre-fills the
channels it can see and sensible defaults for everything else. Rename
each `"instrument_chN"` key to the real role you identified (`drums`,
`bass`, `guitar`, `piano`, `strings`, ...) and adjust `reference_chord`/
`filter_stabs`/`mode` per instrument as needed.

Channels 8 and 9 default to `"mode": "absolute"` (no reference_chord/
filter_stabs) — Yamaha's Rhythm1/Rhythm2 convention, both typically
percussion (not just channel 9, the stricter GM-only convention) — override
if step 3 says otherwise for this particular style. Every other channel
defaults to `"mode": "chord_relative"`, `"reference_chord": "C7"`,
`"filter_stabs": false` — a starting point, not a claim about what that
channel actually is.

Channels 0-7 (0-indexed) are excluded by default — on a real Yamaha
keyboard these are reserved for the performer's own live playing, never
style data (see step 3 of the workflow doc). If any show up in the CSV,
they're almost certainly melody-track leftovers from whatever the `.sty`
was originally built from. Pass `--include-melody-channels` to see them
anyway (e.g. to double-check nothing relevant got excluded).

Usage:
    python3 scripts/scaffold_instruments.py --csv sortie.csv > instruments_draft.json
"""
from __future__ import annotations

import argparse
import json
import sys


def detect_channels(csv_path: str) -> list[int]:
    channels: set[int] = set()
    with open(csv_path) as f:
        for line in f:
            parts = [p.strip() for p in line.split(",")]
            if len(parts) < 4:
                continue
            if parts[2].endswith("_c") and parts[2] != "End_track":
                try:
                    channels.add(int(parts[3]))
                except ValueError:
                    continue
    return sorted(channels)


def default_entry(channel: int) -> dict:
    if channel in (8, 9):  # Yamaha Rhythm1/Rhythm2 -- both typically percussion,
                            # not just channel 9 (the stricter GM-only convention)
                            # -- override if step 3 says otherwise for this style
        return {
            "channel": channel,
            "mode": "absolute",
            "humanize": {"timing_jitter_ms": [-6, 6], "velocity_jitter": [-10, 8]},
        }
    return {
        "channel": channel,
        "mode": "chord_relative",
        "reference_chord": "C7",
        "default_role": "root",
        "filter_stabs": False,
        "humanize": {"timing_jitter_ms": [-8, 8], "velocity_jitter": [-8, 8]},
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--csv", required=True, help="sortie.csv (step 1 output)")
    parser.add_argument(
        "--include-melody-channels", action="store_true",
        help="Also include channels 0-7 (normally excluded -- see module docstring)",
    )
    args = parser.parse_args()

    all_channels = detect_channels(args.csv)
    if not all_channels:
        print(f"No channel-carrying events found in {args.csv}", file=sys.stderr)
        raise SystemExit(1)

    melody_channels = [ch for ch in all_channels if ch < 8]
    style_channels = [ch for ch in all_channels if ch >= 8]

    if melody_channels and not args.include_melody_channels:
        print(
            f"# Excluded channel(s) {melody_channels}: 0-7 is never style data on "
            f"a real Yamaha keyboard, almost certainly melody-track leftovers. "
            f"Pass --include-melody-channels to see them anyway.",
            file=sys.stderr,
        )
    channels = all_channels if args.include_melody_channels else style_channels

    if not channels:
        print(
            f"No style channel (8-15) found -- only {melody_channels}, all excluded. "
            f"Pass --include-melody-channels if this .sty genuinely uses channels 0-7.",
            file=sys.stderr,
        )
        raise SystemExit(1)

    skeleton = {f"instrument_ch{ch}": default_entry(ch) for ch in channels}
    print(json.dumps(skeleton, indent=2))
    print(
        f"# {len(channels)} channel(s) found: {channels}. Rename each "
        f"\"instrument_chN\" key to the real role from step 3, adjust "
        f"reference_chord/filter_stabs/mode as needed.",
        file=sys.stderr,
    )


if __name__ == "__main__":
    main()
