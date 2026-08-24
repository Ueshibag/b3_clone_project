#!/usr/bin/env python3
"""
build_from_bb_pattern.py

Splits a BackupBand pattern exported via StyleEdit's "Make MIDI" (see
scripts/parse_bb_style.py and docs/decisions.md) into our own format:
a "main" pattern (the long track) plus an optional "tag ending" pattern
(the short track, if present -- BB's VARFLAG_DEFAULT_END mechanism,
see Style::tag_endings). Writes <pattern_id>.mid/.roles.json and, if a
second track exists, <pattern_id>_end.mid/.roles.json.

BB-exported files are typically SMF format 1 with either 1 track (no
dedicated tag ending -- BB falls back to the style's shared default) or
2 tracks (track 0 = main loop, track 1 = short tag ending), confirmed
empirically across drum/bass/guitar exports from several styles this
session. More than 2 tracks is treated as an error rather than guessed
at silently.

Channel is used AS EXPORTED by BB, not remapped (project decision) --
this script does not change it, just reports what it finds.

Usage:
    # Instrument absolu (batterie) :
    python3 scripts/build_from_bb_pattern.py \\
        --midi BeBopV.MID --instrument drums --mode absolute \\
        --pattern-id verse_a --out-dir path/to/Style/patterns

    # Instrument chord_relative (basse/guitare/pad) :
    python3 scripts/build_from_bb_pattern.py \\
        --midi Blues_RockV.MID --instrument bass --mode chord_relative \\
        --reference-chord C7 --pattern-id verse_a --out-dir path/to/Style/patterns \\
        --humanize-timing -8 8 --humanize-velocity -8 8
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

import mido

# Reprises telles quelles de build_all_sections.py -- fonctions pures,
# agnostiques de la source (Yamaha ou BackupBand).
CHORD_QUALITY_INTERVALS: dict[str, dict[int, str]] = {
    "maj": {0: "root", 4: "third", 7: "fifth"},
    "maj7": {0: "root", 4: "third", 7: "fifth", 11: "seventh"},
    "7": {0: "root", 4: "third", 7: "fifth", 10: "seventh"},
    "min": {0: "root", 3: "third", 7: "fifth"},
    "m": {0: "root", 3: "third", 7: "fifth"},
    "min7": {0: "root", 3: "third", 7: "fifth", 10: "seventh"},
    "m7": {0: "root", 3: "third", 7: "fifth", 10: "seventh"},
}


def pitch_class_roles(reference_chord: str) -> dict[int, str]:
    quality = reference_chord[1:] if reference_chord.upper().startswith("C") else reference_chord
    if quality not in CHORD_QUALITY_INTERVALS:
        raise ValueError(
            f"Unknown reference chord quality '{quality}' (from '{reference_chord}') -- "
            f"known qualities: {sorted(CHORD_QUALITY_INTERVALS)}"
        )
    return CHORD_QUALITY_INTERVALS[quality]


def role_for_note(note: int, roles: dict[int, str]) -> str:
    return roles.get(note % 12, "chord_tone_nearest")


def filter_stabs(notes: list[tuple[int, int, int, int]], tolerance: int = 50
                  ) -> list[tuple[int, int, int, int]]:
    notes_sorted = sorted(notes, key=lambda n: n[0])
    groups: list[list[tuple[int, int, int, int]]] = []
    current: list[tuple[int, int, int, int]] = []
    for n in notes_sorted:
        if current and n[0] - current[0][0] > tolerance:
            groups.append(current)
            current = []
        current.append(n)
    if current:
        groups.append(current)
    result = []
    for g in groups:
        if len(g) >= 2:
            result.extend(g)
    return result


def track_notes(track: mido.MidiTrack) -> tuple[list[tuple[int, int, int, int]], int, int]:
    """Retourne (notes [(tick_on, tick_off, note, vel), ...], canal utilise,
    longueur declaree en ticks). Leve une erreur si la piste utilise plus
    d'un canal (jamais vu dans nos exports BB testes, mais on ne veut pas
    deviner lequel garder si ca arrivait)."""
    t = 0
    length_ticks = 0
    pending: dict[int, tuple[int, int]] = {}
    notes: list[tuple[int, int, int, int]] = []
    channels: set[int] = set()

    for msg in track:
        t += msg.time
        if msg.type == "note_on" and msg.velocity > 0:
            pending[msg.note] = (t, msg.velocity)
            channels.add(msg.channel)
        elif msg.type in ("note_off", "note_on"):  # note_on velocity=0 == note_off
            if msg.note in pending:
                on_tick, vel = pending.pop(msg.note)
                notes.append((on_tick, t, msg.note, vel))
            channels.add(msg.channel)
        elif msg.type == "end_of_track":
            length_ticks = t

    if len(channels) > 1:
        raise ValueError(f"Piste multi-canal ({sorted(channels)}) -- pas géré, cas jamais rencontré à ce jour")
    channel = channels.pop() if channels else 0
    notes.sort()
    if length_ticks == 0 and notes:
        length_ticks = max(n[1] for n in notes)
    return notes, channel, length_ticks


def write_pattern_midi(notes: list[tuple[int, int, int, int]], channel: int, length_ticks: int,
                        ticks_per_quarter: int, out_path: Path) -> None:
    """Meme principe que build_all_sections.py : End of Track positionne
    explicitement à length_ticks, jamais à la dernière note (silence de fin
    sinon mal interprété par le moteur -- voir decisions.md)."""
    mid = mido.MidiFile(ticks_per_beat=ticks_per_quarter)
    track = mido.MidiTrack()
    mid.tracks.append(track)

    flat = []
    for on, off, note, vel in notes:
        flat.append((on, "on", note, vel))
        flat.append((off, "off", note, 0))
    flat.sort(key=lambda e: (e[0], 0 if e[1] == "off" else 1))
    last = 0
    for tick, kind, note, vel in flat:
        delta = max(0, tick - last)
        last = tick
        track.append(mido.Message("note_on" if kind == "on" else "note_off",
                                   channel=channel, note=note, velocity=vel, time=delta))
    remaining = max(0, length_ticks - last)
    if remaining > 0:
        track.append(mido.MetaMessage("end_of_track", time=remaining))
    mid.save(str(out_path))


def write_roles_json(notes: list[tuple[int, int, int, int]], instrument: str, mode: str,
                      length_ticks: int, reference_chord: str | None, default_role: str,
                      humanize_timing: tuple[float, float] | None,
                      humanize_velocity: tuple[float, float] | None, out_path: Path) -> None:
    entry: dict = {"mode": mode}
    if humanize_timing or humanize_velocity:
        h: dict = {}
        if humanize_timing:
            h["timing_jitter_ms"] = list(humanize_timing)
        if humanize_velocity:
            h["velocity_jitter"] = list(humanize_velocity)
        entry["humanize"] = h

    if mode == "chord_relative":
        if not reference_chord:
            raise ValueError("--reference-chord requis pour mode=chord_relative")
        roles = pitch_class_roles(reference_chord)
        entry["default_role"] = default_role
        entry["note_roles"] = {str(n[2]): role_for_note(n[2], roles) for n in notes}

    data = {"length_ticks": length_ticks, "reference_chord": "C", "tracks": {instrument: entry}}
    with open(out_path, "w", encoding="utf-8") as f:
        json.dump(data, f, indent=2, ensure_ascii=False)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--midi", required=True, help="Fichier .mid exporté par StyleEdit (\"Make MIDI\")")
    parser.add_argument("--instrument", required=True, help="Nom d'instrument (clé dans style.json, ex. \"bass\")")
    parser.add_argument("--mode", required=True, choices=["absolute", "chord_relative"])
    parser.add_argument("--pattern-id", required=True, help="Id du pattern principal (ex. \"verse_a\")")
    parser.add_argument("--out-dir", required=True)
    parser.add_argument("--reference-chord", help="Requis si --mode chord_relative (ex. \"C7\")")
    parser.add_argument("--default-role", default="root", choices=list(CHORD_QUALITY_INTERVALS["maj7"].values()) + ["chord_tone_nearest"])
    parser.add_argument("--filter-stabs", action="store_true")
    parser.add_argument("--humanize-timing", type=float, nargs=2, metavar=("MIN", "MAX"))
    parser.add_argument("--humanize-velocity", type=float, nargs=2, metavar=("MIN", "MAX"))
    args = parser.parse_args()

    mid = mido.MidiFile(args.midi)
    if len(mid.tracks) not in (1, 2):
        print(f"Erreur: {args.midi} a {len(mid.tracks)} piste(s) -- seul 1 (pas de fin dédiée) "
              f"ou 2 (corps + fin dédiée) est géré.", file=sys.stderr)
        raise SystemExit(1)

    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    humanize_timing = tuple(args.humanize_timing) if args.humanize_timing else None
    humanize_velocity = tuple(args.humanize_velocity) if args.humanize_velocity else None

    def process(track: mido.MidiTrack, pattern_id: str) -> None:
        notes, channel, length_ticks = track_notes(track)
        if args.mode == "chord_relative" and args.filter_stabs:
            # Tolerance PROPORTIONNELLE a la resolution du fichier (1/16 de
            # noire), pas une constante absolue -- une tolerance fixe de 50
            # ticks (pensee pour du Yamaha a 480-1920 ticks/noire) devient
            # absurdement permissive sur un export BB a 24 ticks/noire (plus
            # de deux mesures entieres), fusionnant a tort des notes qui ne
            # devraient pas etre groupees.
            tolerance = max(1, mid.ticks_per_beat // 16)
            notes = filter_stabs(notes, tolerance=tolerance)
        write_pattern_midi(notes, channel, length_ticks, mid.ticks_per_beat, out_dir / f"{pattern_id}.mid")
        write_roles_json(notes, args.instrument, args.mode, length_ticks, args.reference_chord,
                          args.default_role, humanize_timing, humanize_velocity,
                          out_dir / f"{pattern_id}.roles.json")
        print(f"{pattern_id}: {len(notes)} note(s), {length_ticks} ticks, canal {channel}")

    process(mid.tracks[0], args.pattern_id)
    if len(mid.tracks) == 2:
        end_id = f"{args.pattern_id}_end"
        process(mid.tracks[1], end_id)
        print(f"-> ajouter dans style.json: \"tag_endings\": {{\"{args.pattern_id}\": \"{end_id}\"}}")
    else:
        print("-> une seule piste : pas de fin dédiée pour cette variante (repli sur le pool ending partagé)")


if __name__ == "__main__":
    main()
