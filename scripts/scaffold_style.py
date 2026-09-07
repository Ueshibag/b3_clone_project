#!/usr/bin/env python3
"""
scaffold_style.py

Generates a starting style.json skeleton (step 6 of
docs/midi_arranger/sty_conversion_workflow.md) from an already-finalized
instruments.json (step 4 -- real instrument names, correct channels) and
the built patterns/ directory -- saves hand-copying channel numbers and
hand-categorizing each instrument's dashboard_group.

What IS auto-filled reliably:
- "sections": scanned directly from patterns/*.mid filenames (the
  "<section>_<letter>.mid" naming convention build_all_sections.py
  already produces) -- mechanical, not a guess.
- "time_signature": read from the CSV's own Time_signature meta-event,
  if --csv is given.
- Each instrument's "channel": copied straight from instruments.json.
- Each instrument's "dashboard_group":
    - "drums" for every instrument.json entry with "mode": "absolute"
      (already reliably determined at step 4 via the .sty's own Bank
      Select XG drum-mode flag -- see scaffold_instruments.py).
    - "bass" for the single chord_relative instrument with the lowest
      average note pitch, IF --midi is given (validated against two
      already-built, ear-verified styles: exact match both times, by a
      wide margin -- 18-19 semitones below the next-lowest channel in
      both cases, never a close call). Without --midi, no instrument
      gets "bass" automatically -- falls through to "others" instead
      (the safe default), rather than guessing wrong.
    - "others" for everything else (decisions.md's dashboard-grouping
      compromise: never more than 3 buttons -- drums/bass/others).

What is NOT auto-filled, and left as an obvious placeholder needing your
ear (same reason as always -- see scaffold_instruments.py and
gm_program_lookup.py's module docstrings for the evidence): each
instrument's "program" (GM number for FluidSynth playback -- decided by
listening through style_player_cli + generate_fluidsynth_programs.py,
adjusting with gm_program_lookup.py, not derivable from the .sty's own
Program Change data), and the purely descriptive top-level fields
("id"/"name"/"family"/"genre"/"tempo_range"/"swing_ratio") -- nothing in
the .sty tells you what to call the style or how it should be
categorized.

Usage:
    python3 scripts/scaffold_style.py \\
        --instruments instruments.json --patterns-dir path/to/NewStyle/patterns \\
        --csv sortie.csv --midi full.mid > style_draft.json
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path
from collections import defaultdict

import mido

_SECTION_RE = re.compile(r"^([a-z]+)_[a-z]+\.mid$")


def scan_sections(patterns_dir: str) -> dict[str, list[str]]:
    """{"intro": ["intro_a", "intro_b", ...], "main": [...], ...} --
    directement depuis les fichiers .mid presents, groupes par prefixe de
    section (convention "<section>_<lettre>.mid" deja produite par
    build_all_sections.py) -- pas une supposition, une lecture directe de
    ce qui existe reellement sur le disque."""
    sections: dict[str, list[str]] = defaultdict(list)
    for path in sorted(Path(patterns_dir).glob("*.mid")):
        m = _SECTION_RE.match(path.name)
        if not m:
            continue
        sections[m.group(1)].append(path.stem)
    return dict(sections)


def detect_time_signature(csv_path: str) -> str | None:
    with open(csv_path) as f:
        for line in f:
            parts = [p.strip() for p in line.split(",")]
            if len(parts) >= 5 and parts[2] == "Time_signature":
                try:
                    numerator, denom_power = int(parts[3]), int(parts[4])
                    return f"{numerator}/{2 ** denom_power}"
                except ValueError:
                    continue
    return None


def detect_bass_channel(midi_path: str, chord_relative_channels: set[int]) -> int | None:
    """Le canal chord_relative au registre le plus grave -- voir docstring
    du module pour la validation (2/2 sur les styles deja construits,
    ecart large les deux fois, jamais un cas limite). None si aucune note
    trouvee sur aucun de ces canaux."""
    mid = mido.MidiFile(midi_path)
    notes: dict[int, list[int]] = defaultdict(list)
    for track in mid.tracks:
        for msg in track:
            if msg.type == "note_on" and msg.velocity > 0 and msg.channel in chord_relative_channels:
                notes[msg.channel].append(msg.note)
    averages = {ch: sum(n) / len(n) for ch, n in notes.items() if n}
    if not averages:
        return None
    return min(averages, key=averages.get)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--instruments", required=True, help="instruments.json finalise (step 4)")
    parser.add_argument("--patterns-dir", required=True, help="Dossier patterns/ deja construit (step 4)")
    parser.add_argument("--csv", default=None, help="sortie.csv (step 1) -- pour time_signature")
    parser.add_argument("--midi", default=None, help="full.mid (step 1) -- pour detecter le canal de basse")
    args = parser.parse_args()

    instruments = json.loads(Path(args.instruments).read_text(encoding="utf-8"))

    sections = scan_sections(args.patterns_dir)
    if not sections:
        print(f"Aucun pattern .mid trouve dans {args.patterns_dir}", file=sys.stderr)

    chord_relative_channels = {
        cfg["channel"] for cfg in instruments.values()
        if cfg.get("mode") == "chord_relative" and isinstance(cfg.get("channel"), int)
    }
    bass_channel = detect_bass_channel(args.midi, chord_relative_channels) if args.midi else None
    if args.midi and bass_channel is None:
        print("# Avertissement : aucun canal de basse detecte (pas de note trouvee).", file=sys.stderr)

    out_instruments = {}
    for name, cfg in instruments.items():
        channel = cfg["channel"]
        if isinstance(channel, list):
            channel = channel[0]  # canaux fusionnes -- voir decisions.md, prend le premier
        if cfg.get("mode") == "absolute":
            dashboard_group = "drums"
        elif channel == bass_channel:
            dashboard_group = "bass"
        else:
            dashboard_group = "others"
        out_instruments[name] = {
            "channel": channel,
            "program": None,  # A REMPLIR A L'OREILLE -- voir scripts/gm_program_lookup.py
            "dashboard_group": dashboard_group,
        }

    style = {
        "id": "REMPLIR_MOI",
        "name": "Remplir moi",
        "family": "REMPLIR_MOI",
        "genre": "REMPLIR_MOI",
        "time_signature": detect_time_signature(args.csv) if args.csv else "4/4",
        "tempo_range": {"min": None, "max": None, "default": None},  # A REMPLIR
        "swing_ratio": 0.5,
        "sections": sections,
        "instruments": out_instruments,
    }

    print(json.dumps(style, indent=2))
    print(
        f"# {len(out_instruments)} instrument(s), {sum(len(v) for v in sections.values())} pattern(s) "
        f"dans {len(sections)} section(s). Chaque \"program\" reste a determiner a l'oreille "
        f"(scripts/gm_program_lookup.py) -- ainsi que id/name/family/genre/tempo_range.",
        file=sys.stderr,
    )


if __name__ == "__main__":
    main()
