#!/usr/bin/env python3
"""
scripts/generate_styles_catalog.py

Scanne rpi_upper/midi_arranger/styles/*/style.json et produit un catalogue
JSON consolidé pour le dashboard
(rpi_lower/midi_arranger/ui/src/dashboard_ui/styles_catalog.json) -- à
relancer à chaque ajout/modification de style, avant de déployer
rpi_lower/midi_arranger/ui/ vers le RPi5 #2 (voir
rpi_lower/scripts/deploy_ui.sh, qui embarque ce fichier puisqu'il vit dans
l'arborescence ui/).

Les deux Raspberry Pi n'ayant pas de disque partagé, c'est ce fichier --
pas une requête OSC synchrone, peu naturelle avec ce protocole -- qui
transmet au dashboard la liste réelle des familles/styles/instruments.

Un style sans le champ "family" dans son style.json est exclu du catalogue
(avec un avertissement) plutôt que de planter : c'est le signal qu'il s'agit
d'un style de test/démo pas encore rangé dans une famille pour le dashboard.
"""
from __future__ import annotations

import json
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
STYLES_DIR = ROOT / "rpi_upper" / "midi_arranger" / "styles"
OUTPUT_PATH = ROOT / "rpi_lower" / "midi_arranger" / "ui" / "src" / "dashboard_ui" / "styles_catalog.json"

# Le dashboard n'affiche que 3 boutons de controle, quelle que soit la
# richesse reelle de l'accompagnement (ex. BluesRock, 8 canaux) -- chaque
# instrument de style.json doit declarer a quel groupe il appartient via
# "dashboard_group" (voir docs/midi_arranger/spec_bibliotheque_styles.md).
# Un groupe sans aucun instrument n'apparait pas dans le catalogue (ex. un
# style tout percussif n'aurait pas de bouton BASS).
GROUP_ORDER = ["drums", "bass", "others"]
GROUP_LABELS = {"drums": "DRUMS", "bass": "BASS", "others": "OTHERS"}


def build_instrument_groups(instruments_data: dict, style_id: str) -> list[dict]:
    groups: dict[str, list[str]] = {g: [] for g in GROUP_ORDER}
    for instrument_name, cfg in instruments_data.items():
        group = cfg.get("dashboard_group")
        if group not in GROUP_ORDER:
            print(
                f"AVERTISSEMENT: {style_id}/{instrument_name} n'a pas de "
                f"\"dashboard_group\" valide (reçu: {group!r}) -- classé dans "
                f"\"others\" par défaut. Ajouter ce champ dans style.json.",
                file=sys.stderr,
            )
            group = "others"
        groups[group].append(instrument_name)

    return [
        {"group": GROUP_LABELS[g], "instruments": groups[g]}
        for g in GROUP_ORDER if groups[g]
    ]


def main() -> int:
    if not STYLES_DIR.is_dir():
        print(f"ERREUR: dossier styles/ introuvable ({STYLES_DIR})", file=sys.stderr)
        return 1

    families: dict[str, list[dict]] = defaultdict(list)
    skipped: list[str] = []

    for style_dir in sorted(STYLES_DIR.iterdir()):
        style_json_path = style_dir / "style.json"
        if not style_dir.is_dir() or not style_json_path.exists():
            continue

        try:
            data = json.loads(style_json_path.read_text(encoding="utf-8"))
        except json.JSONDecodeError as e:
            print(f"AVERTISSEMENT: {style_json_path} JSON invalide ({e}), ignoré", file=sys.stderr)
            continue

        family = data.get("family", "").strip()
        if not family:
            skipped.append(style_dir.name)
            continue

        instrument_groups = build_instrument_groups(data.get("instruments", {}), data.get("id", style_dir.name))
        families[family].append({
            "id": data["id"],
            "name": data["name"],
            "instrument_groups": instrument_groups,
        })

    catalog = {"families": dict(families)}
    OUTPUT_PATH.parent.mkdir(parents=True, exist_ok=True)
    OUTPUT_PATH.write_text(json.dumps(catalog, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    total_styles = sum(len(v) for v in families.values())
    print(f"Catalogue écrit : {OUTPUT_PATH}")
    print(f"  {total_styles} style(s), {len(families)} famille(s)")
    if skipped:
        print(f"  Ignorés (pas de champ \"family\") : {', '.join(skipped)}", file=sys.stderr)

    return 0


if __name__ == "__main__":
    sys.exit(main())
