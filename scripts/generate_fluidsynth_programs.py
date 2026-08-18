#!/usr/bin/env python3
"""
generate_fluidsynth_programs.py

Generates a FluidSynth "-f" command file selecting the right GM program
for each pitched instrument in a style.json -- works around
style_player_cli not writing Program Change messages into the .mid files
it produces (see step 8 of docs/midi_arranger/sty_conversion_workflow.md
and decisions.md). Without this, every channel plays on FluidSynth's
default (Acoustic Grand Piano) -- audible enough in mid registers
(guitar, piano, strings) to sound plausible, but too weak in the low
register to hear a bassline at all.

Not specific to step 8 -- works from any style.json. Useful any time you
want to manually audition a style's instruments through FluidSynth
without going through style_player_cli.

Usage:
    python3 scripts/generate_fluidsynth_programs.py \\
        --style rpi_upper/midi_arranger/styles/BarryDisco \\
        --out /tmp/fluidsynth_programs.txt

    fluidsynth -a alsa -m alsa_seq -f /tmp/fluidsynth_programs.txt \\
        ~/GeneralUser-GS.sf2 /tmp/demo.mid
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path


def generate_commands(style_json_path: Path) -> list[str]:
    data = json.loads(style_json_path.read_text(encoding="utf-8"))
    lines = []
    for _name, cfg in data.get("instruments", {}).items():
        program = cfg.get("program")
        if program is None:
            continue  # percussion (canal GM 9) ou explicitement sans programme -- rien a selectionner
        lines.append(f"select {cfg['channel']} 1 0 {program}")
    return lines


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--style", required=True, help="Dossier du style (contient style.json)")
    parser.add_argument("--out", required=True, help="Fichier de commandes FluidSynth a ecrire")
    args = parser.parse_args()

    style_json_path = Path(args.style) / "style.json"
    if not style_json_path.exists():
        print(f"style.json introuvable: {style_json_path}", file=sys.stderr)
        raise SystemExit(1)

    commands = generate_commands(style_json_path)
    if not commands:
        print("Aucun instrument avec un programme a selectionner (tous en percussion ?)", file=sys.stderr)

    Path(args.out).write_text("\n".join(commands) + "\n", encoding="utf-8")
    print(f"{len(commands)} commande(s) ecrite(s) dans {args.out}")


if __name__ == "__main__":
    main()
