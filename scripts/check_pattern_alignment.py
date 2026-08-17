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
import json
import sys
from pathlib import Path

import mido


def bar_length_ticks(ticks_per_quarter: int, time_signature: str) -> int:
    beats_per_bar = int(time_signature.split("/")[0])
    return ticks_per_quarter * beats_per_bar


def wanted_length_ticks(roles_json_path: Path) -> int:
    """Longueur VOULUE du pattern, lue depuis roles.json (length_ticks,
    ecrit par build_all_sections.py depuis sections.txt) -- PAS deduite du
    contenu du .mid : un pattern a presque toujours un silence de fin
    (derniere note qui se termine avant la fin theorique de la mesure),
    donc inferer la longueur depuis la derniere note jouee donnerait un
    faux positif quasi systematique."""
    with open(roles_json_path) as f:
        data = json.load(f)
    if "length_ticks" not in data:
        raise ValueError(
            f"{roles_json_path} n'a pas de champ \"length_ticks\" -- regenerer "
            f"avec la version courante de build_all_sections.py."
        )
    return data["length_ticks"]


def ticks_per_quarter_of(midi_path: Path) -> int:
    """Contrairement a la longueur d'un pattern, la resolution (ticks par
    noire) EST fiable directement depuis l'en-tete du .mid -- propriete du
    fichier entier, pas deduite du minutage des notes."""
    return mido.MidiFile(str(midi_path)).ticks_per_beat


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
    skipped = []
    for midi_path in midi_files:
        roles_path = midi_path.parent / f"{midi_path.stem}.roles.json"
        if not roles_path.exists():
            print(f"  {midi_path.stem:15s}: pas de {roles_path.name} -- ignore", file=sys.stderr)
            skipped.append(midi_path.stem)
            continue

        try:
            length_ticks = wanted_length_ticks(roles_path)
        except ValueError as e:
            print(f"Error: {e}", file=sys.stderr)
            raise SystemExit(1) from None
        ticks_per_quarter = ticks_per_quarter_of(midi_path)

        bar_length = bar_length_ticks(ticks_per_quarter, args.time_signature)
        remainder = length_ticks % bar_length
        status = "OK" if remainder == 0 else f"DESALIGNE (reste {remainder}/{bar_length} ticks)"
        print(f"  {midi_path.stem:15s}: {length_ticks:6d} ticks  [{status}]")
        if remainder != 0:
            problems.append((midi_path.stem, length_ticks, remainder))

    print()
    checked = len(midi_files) - len(skipped)
    if not problems:
        print(f"Tous les patterns sont alignes sur des mesures entieres ({checked} verifie(s)) -- rien a corriger.")
    else:
        print(f"{len(problems)} pattern(s) desaligne(s) sur {checked} : {[p[0] for p in problems]}")
        print("Ces patterns ont besoin d'une correction avant l'etape 6.")
        raise SystemExit(1)


if __name__ == "__main__":
    main()
