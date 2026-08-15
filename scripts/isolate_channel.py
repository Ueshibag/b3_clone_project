#!/usr/bin/env python3
"""
isolate_channel.py

Extrait un seul canal MIDI (0-15) d'un fichier .mid, pour l'écoute de
vérification de l'étape 4 du flux de conversion .STY (voir
docs/midi_arranger/sty_conversion_workflow.md).

Conserve les messages meta (tempo, signature rythmique...) qui n'ont pas
de canal, et reporte le temps delta de chaque message écarté sur le
prochain message conservé -- sans ça, le minutage du canal isolé se
désynchronise (les silences entre notes se compriment).

Usage :
    python3 isolate_channel.py entree.mid sortie.mid --channel 0
"""
from __future__ import annotations

import argparse

import mido


def isolate_channel(input_path: str, output_path: str, channel: int) -> None:
    mid = mido.MidiFile(input_path)
    out = mido.MidiFile(ticks_per_beat=mid.ticks_per_beat)

    for track in mid.tracks:
        new_track = mido.MidiTrack()
        accumulated = 0  # temps delta des messages ecartes, reporte sur le suivant conserve

        for msg in track:
            keep = msg.is_meta or not hasattr(msg, "channel") or msg.channel == channel
            if keep:
                new_track.append(msg.copy(time=msg.time + accumulated))
                accumulated = 0
            else:
                accumulated += msg.time

        out.tracks.append(new_track)

    out.save(output_path)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input_midi", help="Fichier .mid source (ex. extrait via midicsv -> reconverti, ou une section deja extraite)")
    parser.add_argument("output_midi", help="Fichier .mid de sortie, un seul canal")
    parser.add_argument("--channel", type=int, required=True, choices=range(16),
                         help="Canal MIDI a isoler, 0-15 (convention 0-indexee du projet)")
    args = parser.parse_args()

    isolate_channel(args.input_midi, args.output_midi, args.channel)
    print(f"Canal {args.channel} isole : {args.input_midi} -> {args.output_midi}")


if __name__ == "__main__":
    main()
