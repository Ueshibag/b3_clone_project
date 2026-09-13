# rpi_upper/midi_arranger/

Sous-système arrangeur automatique, côté moteur (tourne sur ce Pi, à côté
de setBfree).

- `engine/` — moteur temps réel C++ (détection d'accords, orchestration
  des sections de style, métronome, contrôle OSC...). Voir
  `engine/README.md` pour la structure des modules et la compilation.
- `styles/` — bibliothèque de styles : un dossier par style, chacun
  contenant son fichier Yamaha d'origine (`.sty` ou `.prs`, format SFF,
  lu directement par `engine/` via `cadenza_core` au runtime) et un
  `style_meta.json` (nom affiché, famille, corrections manuelles
  d'instrument optionnelles). Lue aussi par
  `scripts/generate_styles_catalog.py` (à la racine du projet) pour
  produire le catalogue transmis au dashboard.
