#!/usr/bin/env python3
"""
check_pattern_alignment.py

Verifies that every pattern .mid produced by build_all_sections.py (step 4
of docs/midi_arranger/sty_conversion_workflow.md) has a total length that's
an exact multiple of one bar -- PatternSequencer's looping logic needs
this exactly, not approximately (step 5).

If everything's already aligned (the common case for a well-formed
Yamaha style, where section markers fall exactly on bar lines), there's
nothing to fix and step 5 is a no-op. This script exists to confirm that
rather than assume it, or to pinpoint exactly which pattern(s) need
correcting if not.

Usage:
    python3 scripts/check_pattern_alignment.py --patterns-dir path/to/NewStyle/patterns \\
        --time-signature 4/4
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

import mido


def bar_length_ticks(ticks_per_quarter: int, time_signature: str) -> int:
    beats_per_bar = int(time_signature.split("/")[0])
    return ticks_per_quarter * beats_per_bar


def pattern_length_ticks(midi_path: Path) -> tuple[int, int]:
    """Retourne (longueur_totale_ticks, ticks_per_quarter)."""
    mid = mido.MidiFile(str(midi_path))
    total = 0
    for track in mid.tracks:
        t = sum(msg.time for msg in track)
        total = max(total, t)
    return total, mid.ticks_per_beat


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--patterns-dir", required=True, help="Dossier contenant les .mid produits par build_all_sections.py")
    parser.add_argument("--time-signature", default="4/4", help="Signature rythmique du style (defaut: 4/4)")
    args = parser.parse_args()

    patterns_dir = Path(args.patterns_dir)
    midi_files = sorted(patterns_dir.glob("*.mid"))
    if not midi_files:
        print(f"Aucun fichier .mid trouve dans {patterns_dir}", file=sys.stderr)
        raise SystemExit(1)

    problems = []
    for midi_path in midi_files:
        length_ticks, ticks_per_quarter = pattern_length_ticks(midi_path)
        bar_length = bar_length_ticks(ticks_per_quarter, args.time_signature)
        remainder = length_ticks % bar_length
        status = "OK" if remainder == 0 else f"DESALIGNE (reste {remainder}/{bar_length} ticks)"
        print(f"  {midi_path.stem:15s}: {length_ticks:6d} ticks  [{status}]")
        if remainder != 0:
            problems.append((midi_path.stem, length_ticks, remainder))

    print()
    if not problems:
        print(f"Tous les patterns sont alignes sur des mesures entieres ({len(midi_files)} verifie(s)) -- rien a corriger.")
    else:
        print(f"{len(problems)} pattern(s) desaligne(s) sur {len(midi_files)} : {[p[0] for p in problems]}")
        print("Ces patterns ont besoin d'une correction avant l'etape 6.")
        raise SystemExit(1)


if __name__ == "__main__":
    main()
