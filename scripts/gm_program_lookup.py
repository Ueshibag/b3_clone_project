#!/usr/bin/env python3
"""
gm_program_lookup.py

Convertit entre la table General MIDI classique (1-128, celle de toutes
les references humaines -- Wikipedia, fiches d'instruments, etc.) et la
valeur BRUTE 0-127 que FluidSynth attend reellement dans son "select"
(voir generate_fluidsynth_programs.py) et dans le Program Change MIDI
sous-jacent -- ces deux numerotations sont decalees d'UN CRAN, une
confusion extremement frequente (voir Wikipedia General_MIDI: "The 0 to
127 numbering is usually only used internally by the synthesizer; the
vast majority of ... devices display these Program Numbers as shown in
the table (1-128)"). Le champ "program" de style.json attend la valeur
BRUTE 0-127 (verifie contre le comportement reel de generate_fluidsynth_
programs.py -> commande "select" de FluidSynth), PAS le numero 1-128 de
la table de reference -- c'est cette confusion qui a produit des
instruments incorrects dans plusieurs styles deja construits (guitare
electrique jazz au lieu d'acoustique steel, cor francais solo au lieu de
pupitre de cuivres, etc.).

Usage :
    # Cherche le programme BRUT (0-127) a mettre dans style.json, par nom
    # (recherche partielle insensible a la casse) :
    python3 scripts/gm_program_lookup.py --name "steel string guitar"

    # Verifie a l'inverse ce qu'un programme BRUT donne joue reellement --
    # utile pour verifier une valeur avant de la commiter :
    python3 scripts/gm_program_lookup.py --raw 26

    # Audite un style.json existant : pour chaque instrument, montre le
    # nom GM que sa valeur "program" actuelle selectionne REELLEMENT --
    # revele d'un coup d'oeil les eventuels decalages d'un cran :
    python3 scripts/gm_program_lookup.py --audit rpi_upper/midi_arranger/styles/BarryDisco/style.json
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

# Table GM standard, noms 1-128 (index de liste = position 1-indexee - 1,
# donc GM_INSTRUMENTS[0] = "Acoustic Grand Piano" = programme humain #1 =
# valeur BRUTE 0 attendue par FluidSynth/style.json).
GM_INSTRUMENTS = [
    "Acoustic Grand Piano", "Bright Acoustic Piano", "Electric Grand Piano", "Honky-tonk Piano",
    "Electric Piano 1", "Electric Piano 2", "Harpsichord", "Clavinet",
    "Celesta", "Glockenspiel", "Music Box", "Vibraphone",
    "Marimba", "Xylophone", "Tubular Bells", "Dulcimer",
    "Drawbar Organ", "Percussive Organ", "Rock Organ", "Church Organ",
    "Reed Organ", "Accordion", "Harmonica", "Tango Accordion",
    "Acoustic Guitar (nylon)", "Acoustic Guitar (steel)", "Electric Guitar (jazz)", "Electric Guitar (clean)",
    "Electric Guitar (muted)", "Overdriven Guitar", "Distortion Guitar", "Guitar Harmonics",
    "Acoustic Bass", "Electric Bass (finger)", "Electric Bass (pick)", "Fretless Bass",
    "Slap Bass 1", "Slap Bass 2", "Synth Bass 1", "Synth Bass 2",
    "Violin", "Viola", "Cello", "Contrabass",
    "Tremolo Strings", "Pizzicato Strings", "Orchestral Harp", "Timpani",
    "String Ensemble 1", "String Ensemble 2", "Synth Strings 1", "Synth Strings 2",
    "Choir Aahs", "Voice Oohs", "Synth Voice", "Orchestra Hit",
    "Trumpet", "Trombone", "Tuba", "Muted Trumpet",
    "French Horn", "Brass Section", "Synth Brass 1", "Synth Brass 2",
    "Soprano Sax", "Alto Sax", "Tenor Sax", "Baritone Sax",
    "Oboe", "English Horn", "Bassoon", "Clarinet",
    "Piccolo", "Flute", "Recorder", "Pan Flute",
    "Blown Bottle", "Shakuhachi", "Whistle", "Ocarina",
    "Lead 1 (square)", "Lead 2 (sawtooth)", "Lead 3 (calliope)", "Lead 4 (chiff)",
    "Lead 5 (charang)", "Lead 6 (voice)", "Lead 7 (fifths)", "Lead 8 (bass + lead)",
    "Pad 1 (new age)", "Pad 2 (warm)", "Pad 3 (polysynth)", "Pad 4 (choir)",
    "Pad 5 (bowed)", "Pad 6 (metallic)", "Pad 7 (halo)", "Pad 8 (sweep)",
    "FX 1 (rain)", "FX 2 (soundtrack)", "FX 3 (crystal)", "FX 4 (atmosphere)",
    "FX 5 (brightness)", "FX 6 (goblins)", "FX 7 (echoes)", "FX 8 (sci-fi)",
    "Sitar", "Banjo", "Shamisen", "Koto",
    "Kalimba", "Bagpipe", "Fiddle", "Shanai",
    "Tinkle Bell", "Agogo", "Steel Drums", "Woodblock",
    "Taiko Drum", "Melodic Tom", "Synth Drum", "Reverse Cymbal",
    "Guitar Fret Noise", "Breath Noise", "Seashore", "Bird Tweet",
    "Telephone Ring", "Helicopter", "Applause", "Gunshot",
]
assert len(GM_INSTRUMENTS) == 128


def raw_to_name(raw: int) -> str:
    if not 0 <= raw <= 127:
        raise ValueError(f"programme brut hors limites (0-127 attendu) : {raw}")
    return GM_INSTRUMENTS[raw]


def search_by_name(query: str) -> list[tuple[int, str]]:
    """Renvoie [(programme_brut_0_127, nom), ...] pour chaque instrument
    dont le nom contient TOUS les mots de *query* (insensible a la casse,
    peu importe l'ordre) -- tolere par exemple "guitar steel" aussi bien
    que "steel guitar", sans exiger la formulation exacte de la table
    (ex. "Acoustic Guitar (steel)", pas "Steel String Guitar" comme disent
    certaines autres tables GM publiees)."""
    words = query.lower().split()
    return [(raw, name) for raw, name in enumerate(GM_INSTRUMENTS)
            if all(w in name.lower() for w in words)]


def audit_style_json(style_json_path: Path) -> None:
    data = json.loads(style_json_path.read_text(encoding="utf-8"))
    print(f"Audit de {style_json_path} :\n")
    any_pitched = False
    for name, cfg in data.get("instruments", {}).items():
        raw = cfg.get("program")
        channel = cfg.get("channel")
        if raw is None:
            print(f"  {name:<12} canal {channel:<3} -- pas de programme (percussion ?)")
            continue
        any_pitched = True
        try:
            actual = raw_to_name(raw)
        except ValueError as e:
            print(f"  {name:<12} canal {channel:<3} programme {raw:<4} -- INVALIDE ({e})")
            continue
        print(f"  {name:<12} canal {channel:<3} programme {raw:<4} -> joue reellement : {actual}")
    if not any_pitched:
        print("  (aucun instrument avec programme -- tout en percussion ?)")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--name", help="Cherche le programme brut (0-127) par nom (recherche partielle)")
    group.add_argument("--raw", type=int, help="Montre quel instrument un programme brut (0-127) selectionne reellement")
    group.add_argument("--audit", help="Chemin vers un style.json a auditer entierement")
    args = parser.parse_args()

    if args.name is not None:
        matches = search_by_name(args.name)
        if not matches:
            print(f"Aucun instrument GM ne correspond a '{args.name}'.", file=sys.stderr)
            raise SystemExit(1)
        print(f"{len(matches)} correspondance(s) pour '{args.name}' "
              f"(valeur a mettre dans style.json -> nom GM) :\n")
        for raw, name in matches:
            print(f"  \"program\": {raw:<4} -> {name}")

    elif args.raw is not None:
        try:
            print(f"{args.raw} -> {raw_to_name(args.raw)}")
        except ValueError as e:
            print(str(e), file=sys.stderr)
            raise SystemExit(1)

    elif args.audit is not None:
        path = Path(args.audit)
        if not path.exists():
            print(f"Fichier introuvable : {path}", file=sys.stderr)
            raise SystemExit(1)
        audit_style_json(path)


if __name__ == "__main__":
    main()
