#!/usr/bin/env python3
"""
scripts/generate_styles_catalog.py

Scanne rpi_upper/midi_arranger/styles/*/ et produit un catalogue JSON
consolidé pour le dashboard
(rpi_lower/midi_arranger/ui/src/dashboard_ui/styles_catalog.json) -- à
relancer à chaque ajout/modification de style, avant de déployer
rpi_lower/midi_arranger/ui/ vers le RPi5 #2 (voir
rpi_lower/scripts/deploy_ui.sh, qui embarque ce fichier puisqu'il vit dans
l'arborescence ui/).

Les deux Raspberry Pi n'ayant pas de disque partagé, c'est ce fichier --
pas une requête OSC synchrone, peu naturelle avec ce protocole -- qui
transmet au dashboard la liste réelle des familles/styles/instruments.

TOUS les styles sont traités de la même façon (decision utilisateur --
l'ancien pipeline manuel de conversion, retire du depot -- voir
decisions.md pour l'historique, n'est plus lu du tout ici, meme pour les
styles qui avaient un style.json ecrit a la main) :

  - "instrument_groups" (DRUMS/BASS/OTHERS) derives automatiquement du
    .sty via sty-to-cstyle (cadenza_core) : percussion (indicateur XG
    fiable, voir Bank Select) -> DRUMS ; nom de partie contenant "bass"
    (etiquette CASM) -> BASS ; sinon -> OTHERS. Voir decisions.md pour la
    validation de cette regle (13/13 sur les styles deja construits avant
    ce changement).
  - "id"/"name" : le nom du DOSSIER par defaut (ex. "BarryDisco"), sauf
    surcharge via un style_meta.json optionnel dans le dossier du style
    ({"name": "...", "family": "...", "genre": "..."}).
  - "family" : lue depuis ce meme style_meta.json, sinon "Non classé" --
    INCLUS dans le catalogue quand meme (jamais exclu faute de
    classification).

style.json (s'il en reste un dans un dossier de style, laisse par
l'ancien pipeline manuel) n'est plus lu par ce script -- un .sty reste
necessaire dans chaque dossier de style pour que ce dernier soit
catalogue.
"""
from __future__ import annotations

import json
import subprocess
import sys
import tempfile
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
STYLES_DIR = ROOT / "rpi_upper" / "midi_arranger" / "styles"
OUTPUT_PATH = ROOT / "rpi_lower" / "midi_arranger" / "ui" / "src" / "dashboard_ui" / "styles_catalog.json"
ENGINE_DIR = ROOT / "rpi_upper" / "midi_arranger" / "engine"

# Le dashboard n'affiche que 3 boutons de controle, quelle que soit la
# richesse reelle de l'accompagnement (ex. BluesRock, 8 canaux) -- decision
# actee dans decisions.md.
GROUP_ORDER = ["drums", "bass", "others"]
GROUP_LABELS = {"drums": "DRUMS", "bass": "BASS", "others": "OTHERS"}

UNSORTED_FAMILY = "Non classé"


def find_sty_to_cstyle_binary() -> Path | None:
    """Cherche le binaire sty-to-cstyle deja compile (voir
    third_party/cadenza_core/CMakeLists.txt) dans les emplacements de
    build habituels de ce projet -- pas construit automatiquement ici
    (compiler depuis Python serait lent a chaque lancement du catalogue),
    l'utilisateur doit l'avoir deja fait une fois via :
      cmake --build <dossier_build> --target sty-to-cstyle"""
    candidates = list(ENGINE_DIR.glob("build/*/third_party/cadenza_core/sty-to-cstyle"))
    return candidates[0] if candidates else None


def find_sty_file(style_dir: Path) -> Path | None:
    # .prs (Pro Style, certains claviers Yamaha comme le PSR-S910) utilise
    # EXACTEMENT le meme format binaire interne que .sty (verifie -- en-tete
    # MIDI standard + marqueur "SFF1" identique, sty-to-cstyle le lit sans
    # aucune conversion). Meme priorite que .sty/.STY, pas de renommage
    # necessaire cote utilisateur.
    matches = (list(style_dir.glob("*.sty")) + list(style_dir.glob("*.STY")) +
               list(style_dir.glob("*.prs")) + list(style_dir.glob("*.PRS")))
    return matches[0] if matches else None


def derive_instrument_groups_from_sty(sty_path: Path, sty_to_cstyle_bin: Path) -> list[dict]:
    """Convertit le .sty via sty-to-cstyle puis derive dashboard_group par
    partie -- voir docstring du module pour la regle exacte. Leve
    RuntimeError si la conversion echoue (fichier .sty corrompu/non
    reconnu -- voir IMPLEMENTED.md, ~98% de conversion propre, pas 100%)."""
    with tempfile.TemporaryDirectory() as tmp:
        cstyle_path = Path(tmp) / "out.cstyle"
        result = subprocess.run(
            [str(sty_to_cstyle_bin), str(sty_path), str(cstyle_path)],
            capture_output=True, text=True, timeout=30,
        )
        if result.returncode != 0 or not cstyle_path.exists():
            raise RuntimeError(f"sty-to-cstyle a échoué sur {sty_path}: {result.stdout}{result.stderr}")
        data = json.loads(cstyle_path.read_text(encoding="utf-8"))

    # Bug reel trouve a l'ecoute (Chicago12bar, canal 14 "pad" toujours
    # audible meme avec OTHERS coupe) : l'hypothese "toutes les sections
    # partagent le meme ensemble de parties" est FAUSSE en general -- un
    # canal peut n'apparaitre que dans certaines sections (ex. absent des
    # Fill, present dans les Main/Intro/Ending). Se limiter a la premiere
    # section fait manquer ces canaux, qui restent alors injoignables par
    # aucun bouton DRUMS/BASS/OTHERS et jouent en permanence quel que soit
    # leur etat (voir StyleOrchestrator::instrument_enabled -- une cle
    # absente de la table est traitee comme "actif" par defaut). Il faut
    # l'UNION des canaux sur TOUTES les sections, pas juste la premiere.
    sections = data.get("sections", {})
    if not sections:
        return []

    groups: dict[str, list[str]] = {g: [] for g in GROUP_ORDER}
    seen_names: set[str] = set()
    for section in sections.values():
        for part in section.get("parts", []):
            name = part.get("name", "")
            if name in seen_names:
                continue
            seen_names.add(name)
            if part.get("percussion"):
                group = "drums"
            elif "bass" in name.lower():
                group = "bass"
            else:
                group = "others"
            groups[group].append(name)

    return [
        {"group": GROUP_LABELS[g], "instruments": groups[g]}
        for g in GROUP_ORDER if groups[g]
    ]


def main() -> int:
    if not STYLES_DIR.is_dir():
        print(f"ERREUR: dossier styles/ introuvable ({STYLES_DIR})", file=sys.stderr)
        return 1

    families: dict[str, list[dict]] = defaultdict(list)
    sty_to_cstyle_bin = find_sty_to_cstyle_binary()

    for style_dir in sorted(STYLES_DIR.iterdir()):
        if not style_dir.is_dir():
            continue

        sty_path = find_sty_file(style_dir)
        if sty_path is None:
            print(
                f"AVERTISSEMENT: {style_dir.name} n'a pas de fichier .sty/.prs -- ignoré. "
                f"Remettre le .sty/.prs d'origine dans ce dossier pour le récupérer.",
                file=sys.stderr,
            )
            continue

        if sty_to_cstyle_bin is None:
            print(
                "ERREUR: sty-to-cstyle introuvable (necessaire pour cataloguer "
                f"{style_dir.name}). Le compiler d'abord :\n"
                "  cmake --build rpi_upper/midi_arranger/engine/build/<preset> "
                "--target sty-to-cstyle",
                file=sys.stderr,
            )
            return 1

        try:
            instrument_groups = derive_instrument_groups_from_sty(sty_path, sty_to_cstyle_bin)
        except (RuntimeError, json.JSONDecodeError, subprocess.TimeoutExpired) as e:
            print(f"AVERTISSEMENT: {style_dir.name} ({sty_path.name}) : {e} -- ignoré", file=sys.stderr)
            continue

        meta_path = style_dir / "style_meta.json"
        name = style_dir.name
        family = UNSORTED_FAMILY
        if meta_path.exists():
            try:
                meta = json.loads(meta_path.read_text(encoding="utf-8"))
                name = meta.get("name", "").strip() or name
                family = meta.get("family", "").strip() or UNSORTED_FAMILY
            except json.JSONDecodeError as e:
                print(f"AVERTISSEMENT: {meta_path} JSON invalide ({e}), valeurs par défaut utilisées", file=sys.stderr)

        families[family].append({
            "id": style_dir.name,
            "name": name,
            "instrument_groups": instrument_groups,
        })

    catalog = {"families": dict(families)}
    OUTPUT_PATH.parent.mkdir(parents=True, exist_ok=True)
    OUTPUT_PATH.write_text(json.dumps(catalog, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    total_styles = sum(len(v) for v in families.values())
    print(f"Catalogue écrit : {OUTPUT_PATH}")
    print(f"  {total_styles} style(s), {len(families)} famille(s)")

    return 0


if __name__ == "__main__":
    sys.exit(main())
