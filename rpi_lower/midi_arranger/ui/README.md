# rpi_lower/midi_arranger/ui/

GUI PySide6 de contrôle de l'arrangeur (écran du clavier inférieur), style
vintage Hammond B3 (LEDs à relief, afficheurs 7-segments, boutons ivoire
biseautés). Anciennement `dashboard_ui/`.

## Organisation

- `src/dashboard_ui/` — package Python (le nom interne du package reste
  `dashboard_ui` malgré le renommage du dossier conteneur en `ui/` — aucun
  import n'a besoin d'être changé, seuls les chemins de déploiement
  changent)
  - `vintage/` — widgets réutilisables (thème, boutons, LEDs, 7-segments,
    slider) partagés dans toute l'interface
  - `main_window.py` — assemblage des panneaux (RYTHME/TEMPO, STYLE,
    ARRANGER/VOLUME)
  - `osc_client.py` — client OSC vers le moteur (`rpi_upper/midi_arranger/engine/`)
  - `styles_catalog.json` — ⚠️ **régénérable** (voir
    `scripts/generate_styles_catalog.py` à la racine du projet), jamais
    modifié à la main
- `tests/` — tests pytest (client OSC, chargement du catalogue)

## Développement

```
python3 -m venv .venv && .venv/bin/pip install -e .[dev]
PYTHONPATH=src .venv/bin/pytest tests/
```

## Déploiement RPi5

Voir `rpi_lower/scripts/deploy_ui.sh` (à la racine du projet).
