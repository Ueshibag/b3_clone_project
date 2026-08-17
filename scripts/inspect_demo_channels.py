#!/usr/bin/env python3
"""
inspect_demo_channels.py

Diagnostic rapide pour "je n'entends que la batterie" : liste, pour
chaque canal MIDI present dans un fichier .mid, le nombre de note_on
reels (velocity > 0) qu'il contient. Distingue un probleme de GENERATION
(canal absent ou vide -- le probleme est en amont, dans style_player_cli
ou le style lui-meme) d'un probleme de LECTURE (canal present avec des
notes, mais inaudible -- le probleme est cote FluidSynth/soundfont).

Usage:
    python3 scripts/inspect_demo_channels.py --midi /tmp/barrydisco_demo.mid
"""
from __future__ import annotations

import argparse
from collections import Counter

import mido


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--midi", required=True)
    args = parser.parse_args()

    mid = mido.MidiFile(args.midi)
    counts: Counter = Counter()
    programs: dict[int, int] = {}

    for track in mid.tracks:
        for msg in track:
            if msg.type == "note_on" and msg.velocity > 0:
                counts[msg.channel] += 1
            elif msg.type == "program_change":
                programs[msg.channel] = msg.program

    print(f"Fichier: {args.midi}\n")
    if not counts:
        print("AUCUNE note trouvee dans tout le fichier -- rien n'a ete genere du tout.")
        return

    print("Canal | Notes | Program Change recu")
    for ch in sorted(counts):
        prog = programs.get(ch, "aucun")
        print(f"  {ch:2d}  | {counts[ch]:5d} | {prog}")

    missing = set(range(16)) - set(counts)
    print(f"\nCanaux sans aucune note: {sorted(missing) if missing else 'aucun'}")


if __name__ == "__main__":
    main()
