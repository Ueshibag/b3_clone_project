#!/usr/bin/env python3
"""
build_all_sections.py

Splits a midicsv-converted Yamaha style (sortie.csv) into per-section .mid
files + roles.json, using the section boundaries found in step 2
(sections.txt) and a per-instrument channel/role configuration confirmed
by ear in step 3 (see docs/midi_arranger/sty_conversion_workflow.md).

Generalized from a one-off script originally hardcoded per style -- this
version takes no per-style constants in the code itself, everything comes
from --sections and --instruments.

Usage:
    python3 scripts/build_all_sections.py \\
        --csv sortie.csv --sections sections.txt \\
        --instruments instruments.json --out-dir path/to/NewStyle/patterns

instruments.json format (one entry per instrument track):
    {
      "drums": {
        "channel": [9, 8],
        "mode": "absolute",
        "humanize": {"timing_jitter_ms": [-6, 6], "velocity_jitter": [-10, 8]}
      },
      "bass": {
        "channel": 1,
        "mode": "chord_relative",
        "reference_chord": "C7",
        "default_role": "root",
        "filter_stabs": false,
        "humanize": {"timing_jitter_ms": [-8, 5], "velocity_jitter": [-6, 5]}
      }
    }

"channel" accepts a single int or a list of ints -- a list merges several
source channels into ONE output instrument, all written to the FIRST
channel in the list (e.g. Yamaha's Rhythm1+Rhythm2 both need to end up on
MIDI channel 9 so FluidSynth's GM percussion mapping applies to both --
two separate instruments on different channels couldn't both get that
treatment, see docs/midi_arranger/decisions.md). Each source channel is
paired independently before merging, so a note_on on one channel is never
incorrectly closed by a note_off from another.

"reference_chord" is always rooted on C (the project's convention -- the
voicing engine transposes at runtime to whatever chord is actually
detected); only the quality suffix matters ("7", "maj7", "min7", "maj",
"min"). "filter_stabs" (default false) drops isolated single notes and
keeps only near-simultaneous groups of >=2 notes -- useful for comping
guitar/piano parts, not for basslines or sustained pads.
"""
from __future__ import annotations

import argparse
import json
import sys
from collections import defaultdict
from pathlib import Path

import mido

# Reference chords are always rooted on C (pitch class 0) -- see module
# docstring. Only the quality suffix is looked up here.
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
    """"C7" -> quality "7", "Cmaj7" -> quality "maj7", etc. -- the leading
    "C" is the project's fixed reference root, only the suffix varies."""
    quality = reference_chord[1:] if reference_chord.upper().startswith("C") else reference_chord
    if quality not in CHORD_QUALITY_INTERVALS:
        raise ValueError(
            f"Unknown reference chord quality '{quality}' (from '{reference_chord}') -- "
            f"known qualities: {sorted(CHORD_QUALITY_INTERVALS)}"
        )
    return CHORD_QUALITY_INTERVALS[quality]


def role_for_note(note: int, roles: dict[int, str]) -> str:
    return roles.get(note % 12, "chord_tone_nearest")


def marker_to_pattern_id(marker_text: str) -> str | None:
    """Yamaha marker text -> our pattern id convention, e.g. "Main A" ->
    "main_a", "Fill In AA" -> "fill_aa", "Intro B" -> "intro_b".

    Returns None for markers that don't match any known section-type
    prefix -- Yamaha style files carry internal format markers alongside
    genuine section markers (e.g. "SFF1", "SInt", both format/header
    identifiers, not playable sections), all using the same Marker_t
    event type. Silently accepting anything unrecognized here would
    create bogus empty/near-empty "patterns" for these non-musical
    markers -- reject explicitly instead, and let the caller warn."""
    text = marker_text.strip().strip('"')
    lower = text.lower()
    for prefix, out_prefix in (("intro ", "intro_"), ("ending ", "ending_"), ("main ", "main_")):
        if lower.startswith(prefix):
            return out_prefix + lower[len(prefix):].replace(" ", "")
    if lower.startswith("fill in "):
        return "fill_" + lower[len("fill in "):].replace(" ", "")
    if lower.startswith("fill "):
        return "fill_" + lower[len("fill "):].replace(" ", "")
    if lower.startswith("break"):
        return "break"
    return None


def parse_sections(sections_path: str, total_ticks: int) -> list[tuple[str, int, int]]:
    """Reads step 2's sections.txt (raw `grep "Marker_t" sortie.csv` output)
    and derives [start, end) tick ranges: each section runs from its own
    marker's tick to the next marker's tick (or to total_ticks for the
    last one). Markers that don't match a known section-type prefix
    (see marker_to_pattern_id) are skipped with a warning -- these are
    Yamaha format/header markers, not playable sections."""
    markers: list[tuple[int, str]] = []
    with open(sections_path) as f:
        for line in f:
            parts = [p.strip() for p in line.split(",", 3)]
            if len(parts) < 4 or parts[2] != "Marker_t":
                continue
            pattern_id = marker_to_pattern_id(parts[3])
            if pattern_id is None:
                print(f"Skipping non-section marker: {parts[3]} (not a recognized section type)", file=sys.stderr)
                continue
            tick = int(parts[1])
            markers.append((tick, pattern_id))

    markers.sort(key=lambda m: m[0])
    sections = []
    for i, (tick, pattern_id) in enumerate(markers):
        end = markers[i + 1][0] if i + 1 < len(markers) else total_ticks
        sections.append((pattern_id, tick, end))
    return sections


def parse_csv(csv_path: str) -> tuple[int, dict[int, list[tuple[int, str, int, int]]], int]:
    """Returns (ticks_per_quarter, {channel: [(tick, kind, note, vel), ...]}, total_ticks)."""
    ticks_per_quarter = None
    all_events: dict[int, list[tuple[int, str, int, int]]] = defaultdict(list)
    max_tick = 0

    with open(csv_path) as f:
        for line in f:
            parts = [p.strip() for p in line.split(",")]
            if len(parts) < 3:
                continue
            if parts[2] == "Header":
                # Track, Time, Header, format, ntrks, division
                ticks_per_quarter = int(parts[5])
                continue
            try:
                tick = int(parts[1])
            except ValueError:
                continue
            max_tick = max(max_tick, tick)
            kind = parts[2]
            if kind in ("Note_on_c", "Note_off_c") and len(parts) >= 6:
                ch, note, vel = int(parts[3]), int(parts[4]), int(parts[5])
                all_events[ch].append((tick, kind, note, vel))

    if ticks_per_quarter is None:
        raise ValueError(f"No Header line found in {csv_path} -- can't determine ticks-per-quarter")

    return ticks_per_quarter, all_events, max_tick


def pair_notes(events: list[tuple[int, str, int, int]], start: int, end: int
               ) -> list[tuple[int, int, int, int]]:
    """Paired on/off events restricted to [start, end), tick relative to start."""
    ev = sorted((e for e in events if start <= e[0] < end), key=lambda e: e[0])
    pending: dict[int, tuple[int, int]] = {}
    notes = []
    for tick, kind, note, vel in ev:
        if kind == "Note_on_c" and vel > 0:
            pending[note] = (tick, vel)
        else:
            if note in pending:
                on_tick, on_vel = pending.pop(note)
                notes.append((on_tick - start, min(tick, end) - start, note, on_vel))
    notes.sort()
    return notes


def filter_stabs(notes: list[tuple[int, int, int, int]], tolerance: int = 50
                  ) -> list[tuple[int, int, int, int]]:
    """Keeps only groups of >=2 near-simultaneous notes (chords), drops
    isolated passing notes/licks."""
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


def make_midi(tracks: dict[str, tuple[list[tuple[int, int, int, int]], int]],
              out_path: str, ticks_per_quarter: int, length_ticks: int) -> None:
    mid = mido.MidiFile(ticks_per_beat=ticks_per_quarter)

    def make_track(notes: list[tuple[int, int, int, int]], channel: int) -> mido.MidiTrack:
        track = mido.MidiTrack()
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
        # Positionne EXPLICITEMENT le End of Track a la longueur reelle de la
        # section (length_ticks, calculee dans main() depuis sections.txt),
        # pas a la derniere note jouee -- sinon un silence de fin (tres
        # courant musicalement) laisserait mido placer le marqueur trop tot.
        # C'est CE marqueur, et lui seul, que le moteur C++ lit pour
        # pattern.length_ticks (voir MidiFile::read -- roles.json n'entre
        # jamais en jeu pour cette valeur cote moteur). Un decalage ici s'est
        # deja traduit par une perte de temps systematique et reproductible
        # a chaque transition de section dans style_player_cli.
        remaining = max(0, length_ticks - last)
        if remaining > 0:
            track.append(mido.MetaMessage("end_of_track", time=remaining))
        return track

    for notes, channel in tracks.values():
        mid.tracks.append(make_track(notes, channel))
    mid.save(out_path)


def build_roles_json(instruments_config: dict, notes_by_instrument: dict[str, list], length_ticks: int) -> dict:
    tracks = {}
    for name, cfg in instruments_config.items():
        entry: dict = {"mode": cfg["mode"]}
        if "humanize" in cfg:
            entry["humanize"] = cfg["humanize"]
        if cfg["mode"] == "chord_relative":
            roles = pitch_class_roles(cfg["reference_chord"])
            entry["default_role"] = cfg.get("default_role", "root")
            entry["note_roles"] = {
                str(n[2]): role_for_note(n[2], roles) for n in notes_by_instrument[name]
            }
        tracks[name] = entry
    # reference_chord vit au niveau du PATTERN entier (pas par piste), et le
    # moteur (voir style_loader.cpp / pattern_sequencer.cpp) n'en lit que la
    # RACINE via voicing_engine::pitch_class_from_note_name -- jamais une
    # qualite complete ("C7", "Cmaj7"). La qualite est deja entierement
    # encodee dans note_roles de chaque piste (racine/tierce/quinte/
    # septieme), calculee a l'extraction ci-dessus. Vu que le projet fixe
    # systematiquement la racine sur Do (voir sty_conversion_workflow.md),
    # cette valeur est toujours simplement "C" -- ecrite meme si aucune
    # piste n'est chord_relative, inoffensif dans ce cas.
    return {"length_ticks": length_ticks, "reference_chord": "C", "tracks": tracks}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--csv", required=True, help="sortie.csv (step 1 output)")
    parser.add_argument("--sections", required=True, help="sections.txt (step 2 output)")
    parser.add_argument("--instruments", required=True, help="instruments.json (channel/role config, see module docstring)")
    parser.add_argument("--out-dir", required=True, help="Output directory for <pattern_id>.mid / .roles.json")
    args = parser.parse_args()

    with open(args.instruments) as f:
        instruments_config = json.load(f)

    try:
        ticks_per_quarter, all_events, total_ticks = parse_csv(args.csv)
        sections = parse_sections(args.sections, total_ticks)
    except (ValueError, FileNotFoundError) as e:
        print(f"Error: {e}", file=sys.stderr)
        raise SystemExit(1) from None

    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    for idx, (pattern_id, start, end) in enumerate(sections):
        length_ticks = end - start  # longueur DECLAREE -- jamais gonflee, c'est elle qui compte pour l'alignement
        notes_by_instrument: dict[str, list] = {}
        tracks_for_midi: dict[str, tuple[list, int]] = {}

        # Le decoupage des notes (pair_notes) est exclusif sur `end` -- correct
        # pour les bornes internes (evite qu'une note pile sur une limite ne
        # se retrouve dupliquee dans les deux sections adjacentes), mais la
        # toute derniere section n'a pas de section suivante pour "absorber"
        # une note qui tomberait pile sur max_tick : on gonfle SEULEMENT la
        # borne de decoupage (+1), jamais la longueur declaree ci-dessus.
        is_last_section = idx == len(sections) - 1
        slice_end = end + 1 if is_last_section else end

        for name, cfg in instruments_config.items():
            # "channel" peut etre un seul entier ou une liste -- plusieurs
            # canaux sources fusionnes en UN SEUL instrument de sortie (ex.
            # Rhythm1+Rhythm2 Yamaha, tous deux du canal de percussion GM 9,
            # qui doivent finir sur le MEME canal de sortie pour beneficier
            # du traitement percussion special de FluidSynth -- deux
            # instruments distincts sur des canaux differents ne le
            # pourraient pas, voir docs/midi_arranger/decisions.md).
            # Chaque canal est apparie SEPAREMENT (pair_notes) avant fusion,
            # jamais les evenements bruts directement -- sinon une note_on
            # sur un canal pourrait par erreur se faire clore par un
            # note_off d'un autre canal portant le meme numero de note.
            source_channels = cfg["channel"] if isinstance(cfg["channel"], list) else [cfg["channel"]]
            output_channel = source_channels[0]  # canal ecrit dans le .mid -- convention : le premier de la liste

            notes = []
            for ch in source_channels:
                notes.extend(pair_notes(all_events[ch], start, slice_end))
            notes.sort()

            if cfg.get("filter_stabs", False):
                notes = filter_stabs(notes)
            notes_by_instrument[name] = notes
            tracks_for_midi[name] = (notes, output_channel)

        make_midi(tracks_for_midi, str(out_dir / f"{pattern_id}.mid"), ticks_per_quarter, length_ticks)

        try:
            roles = build_roles_json(instruments_config, notes_by_instrument, length_ticks)
        except ValueError as e:
            print(f"Error: {e}", file=sys.stderr)
            raise SystemExit(1) from None
        with open(out_dir / f"{pattern_id}.roles.json", "w") as f:
            json.dump(roles, f, indent=2, ensure_ascii=False)

        counts = ", ".join(f"{name}={len(notes_by_instrument[name])}" for name in instruments_config)
        print(f"{pattern_id:10s}: {length_ticks:6d} ticks | {counts}")

    print("\nDone.")


if __name__ == "__main__":
    main()
