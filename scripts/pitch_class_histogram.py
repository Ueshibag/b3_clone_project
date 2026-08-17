#!/usr/bin/env python3
"""
pitch_class_histogram.py

Counts how often each pitch class (note % 12 -- note name, ignoring
octave) appears in an isolated MIDI channel, to help choose the right
`reference_chord` quality for instruments.json (step 4 of
docs/midi_arranger/sty_conversion_workflow.md).

A MIDI note number encodes an exact pitch, octave included (note 60 =
middle C, note 72 = the C an octave above -- different numbers, same
underlying note). "Pitch class" = note % 12, keeping only "which of the
12 notes within an octave" and discarding the octave. This is what
matters for reference_chord: a chord's identity depends on which note
NAMES are present, not which octave they happen to sound in.

Works directly on the whole style (`full.mid`, all channels) via
--channel -- no need to pre-isolate a channel with isolate_channel.py
first for this particular tool.

Usage:
    python3 scripts/pitch_class_histogram.py --midi full.mid --channel 10
"""
from __future__ import annotations

import argparse
import sys
from collections import Counter

import mido

PITCH_CLASS_NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]

# Memes qualites que build_all_sections.py -- toujours enracinees sur Do
# (pitch class 0), voir sty_conversion_workflow.md step 4.
CHORD_QUALITY_INTERVALS: dict[str, set[int]] = {
    "maj": {0, 4, 7},
    "maj7": {0, 4, 7, 11},
    "7": {0, 4, 7, 10},
    "min": {0, 3, 7},
    "min7": {0, 3, 7, 10},
}


def pitch_class_histogram(midi_path: str, channel: int | None = None) -> Counter:
    mid = mido.MidiFile(midi_path)
    counts: Counter = Counter()
    for track in mid.tracks:
        for msg in track:
            if msg.type != "note_on" or msg.velocity == 0:
                continue
            if channel is not None and msg.channel != channel:
                continue
            counts[msg.note % 12] += 1
    return counts


def suggest_qualities(present: set[int]) -> list[tuple[str, int, int, int]]:
    """(qualite, notes_couvertes, notes_inattendues, notes_manquantes),
    triees de la meilleure a la moins bonne correspondance -- priorite
    absolue a l'absence de notes inattendues (le signal le plus fiable
    qu'une qualite est fausse), puis a la couverture, puis a la
    simplicite (l'accord le plus simple qui explique tout ce qui est
    present, plutot que de supposer une note qui n'a jamais sonne)."""
    results = []
    for quality, intervals in CHORD_QUALITY_INTERVALS.items():
        matched = len(present & intervals)
        extra = len(present - intervals)
        missing = len(intervals - present)
        results.append((quality, matched, extra, missing))
    results.sort(key=lambda r: (r[2], -r[1], r[3]))
    return results


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--midi", required=True,
                         help="Fichier .mid -- le style entier (full.mid) ou deja isole, selon --channel")
    parser.add_argument("--channel", type=int, default=None, choices=range(16),
                         help="Ne compter que ce canal (0-15). Sans cette option, TOUS les canaux du "
                              "fichier sont melanges -- utile seulement sur un fichier deja isole a un "
                              "seul canal (voir isolate_channel.py) ou pour un usage volontairement global.")
    args = parser.parse_args()

    if args.channel is None:
        print(
            "AVERTISSEMENT: aucun --channel precise -- tous les canaux du fichier "
            "sont melanges dans un seul histogramme, ce qui n'a de sens que si le "
            "fichier ne contient deja qu'un seul canal.",
            file=sys.stderr,
        )

    counts = pitch_class_histogram(args.midi, args.channel)
    if not counts:
        print("Aucune note trouvee dans ce fichier.")
        raise SystemExit(1)

    total = sum(counts.values())
    print(f"{total} note(s) au total.\n")
    print("Histogramme des classes de hauteur (note % 12) :\n")
    for pc in range(12):
        count = counts.get(pc, 0)
        bar = "#" * count
        marker = "  <-- do (racine supposee du projet)" if pc == 0 else ""
        print(f"  {PITCH_CLASS_NAMES[pc]:3s} (pc={pc:2d}): {count:4d}  {bar}{marker}")

    present = {pc for pc, c in counts.items() if c > 0}
    print(f"\nClasses de hauteur presentes : {sorted(PITCH_CLASS_NAMES[pc] for pc in present)}")

    print("\nCorrespondance avec les qualites supportees (meilleure en premier) :")
    for quality, matched, extra, missing in suggest_qualities(present):
        names = [PITCH_CLASS_NAMES[pc] for pc in sorted(CHORD_QUALITY_INTERVALS[quality])]
        flag = "  <-- meilleure correspondance" if (quality, matched, extra, missing) == suggest_qualities(present)[0] else ""
        print(f"  {quality:5s} ({'/'.join(names):15s}): {matched} attendues presentes, "
              f"{extra} inattendue(s), {missing} manquante(s){flag}")

    if present and 0 not in present:
        print(
            "\nATTENTION : aucune note sur la classe 0 (Do) -- la convention du "
            "projet suppose une racine en Do. Soit ce canal n'est pas la racine "
            "attendue, soit ce n'est pas vraiment un accord (ligne de basse en "
            "mouvement, par exemple)."
        )


if __name__ == "__main__":
    main()
