#!/usr/bin/env python3
"""
parse_bb_style.py

Parses a BackupBand style text file (TEMPO/BASS/GTR/DRUM/PAD lines) into a
structured form -- first step of the BackupBand -> our own format pipeline.

Grammar reproduced precisely from loadStyle() in BackupBand's StyleData.c
(src.zip provided by the user):

    TEMPO <n>
    <INSTRUMENT> <programme_GM_optionnel>,<nom1>,<nom2>,...,<nom5>

Where <INSTRUMENT> is one of DRUM/BASS/GTR/PAD, the GM program number is
optional (omitted = a per-instrument default from BB itself), and up to 5
variation names follow, one per letter in order V,C,B,I,E (Verse, Chorus,
Bridge, Intro, End). A name of "/" is shorthand for "<style_name><letter>"
(e.g. "/" in the Chorus slot of style "MOTOWN" resolves to "MOTOWNC").

PROP lines (only known property: RITARD) are recognized but not acted on
-- out of scope for the current converter; flagged on stderr rather than
silently dropped.

Usage:
    python3 scripts/parse_bb_style.py --style /path/to/BB/Styles/Categories/Rock/Blues_Rock
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

# Ordre confirme dans StyleData.c : static const char VariationExts[] = {'V','C','B','I','E'};
VARIATION_LETTERS = ["V", "C", "B", "I", "E"]
INSTRUMENT_KEYWORDS = {"DRUM", "BASS", "GTR", "PAD"}
# Valeurs par defaut de BB si le programme GM est omis (loadStyle(), StyleData.c) --
# DRUM n'a pas de defaut explicite (percussion, le programme GM n'a pas grand sens sur ce canal).
DEFAULT_PROGRAMS = {"BASS": 33, "GTR": 26, "PAD": 48}


def resolve_variation_name(raw: str, style_name: str, index: int) -> str:
    """"/" = raccourci pour "<nom_du_style><lettre_de_variation>" (voir loadStyle())."""
    raw = raw.strip()
    if raw == "/":
        return f"{style_name}{VARIATION_LETTERS[index]}"
    return raw


def parse_instrument_line(rest: str, style_name: str, keyword: str, line_num: int, path: Path
                           ) -> tuple[int, dict[str, str]]:
    """rest = tout ce qui suit le mot-cle, espaces de tete non retires.
    Reproduit precisement la grammaire C : [programme_GM],nom1,...,nom5."""
    rest = rest.lstrip()
    if rest and rest[0] != ",":
        i = 0
        while i < len(rest) and rest[i].isdigit():
            i += 1
        if i == 0:
            print(f"{path}:{line_num}: programme GM attendu avant la virgule, reçu: {rest!r}", file=sys.stderr)
            raise SystemExit(1)
        program = int(rest[:i])
        if program > 127:
            print(f"{path}:{line_num}: programme GM hors plage (>127): {program}", file=sys.stderr)
            raise SystemExit(1)
        rest = rest[i:].lstrip()
    else:
        program = DEFAULT_PROGRAMS.get(keyword, 0)
    if rest.startswith(","):
        rest = rest[1:]

    raw_names = [n.strip() for n in rest.split(",")]
    names: dict[str, str] = {}
    for index, raw in enumerate(raw_names[:5]):
        if not raw:
            continue
        names[VARIATION_LETTERS[index]] = resolve_variation_name(raw, style_name, index)
    return program, names


def parse_bb_style_file(path: Path) -> dict:
    style_name = path.stem
    result: dict = {
        "name": style_name,
        "tempo": 120,  # defaut BB si TEMPO absent (loadStyle())
        "instruments": {},  # DRUM/BASS/GTR/PAD -> {"program": int, "variations": {lettre: nom}}
    }

    with open(path, encoding="utf-8", errors="replace") as f:
        for line_num, raw_line in enumerate(f, start=1):
            line = raw_line.strip()
            if not line:
                continue

            parts = line.split(None, 1)
            keyword = parts[0].strip().upper()
            rest = parts[1] if len(parts) > 1 else ""

            if keyword == "TEMPO":
                try:
                    result["tempo"] = int(rest.strip())
                except ValueError:
                    print(f"{path}:{line_num}: valeur TEMPO invalide: {rest!r}", file=sys.stderr)
                    raise SystemExit(1)
                continue

            if keyword == "PROP":
                print(f"{path}:{line_num}: ligne PROP ({rest.strip()!r}) ignorée -- "
                      f"hors périmètre actuel du convertisseur", file=sys.stderr)
                continue

            if keyword not in INSTRUMENT_KEYWORDS:
                print(f"{path}:{line_num}: mot-clé inconnu: {keyword!r}", file=sys.stderr)
                raise SystemExit(1)

            program, names = parse_instrument_line(rest, style_name, keyword, line_num, path)
            result["instruments"][keyword] = {"program": program, "variations": names}

    return result


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--style", required=True, help="Chemin du fichier de style texte BackupBand")
    args = parser.parse_args()

    parsed = parse_bb_style_file(Path(args.style))
    print(json.dumps(parsed, indent=2, ensure_ascii=False))


if __name__ == "__main__":
    main()
