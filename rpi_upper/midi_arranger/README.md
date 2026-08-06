# rpi_upper/midi_arranger/

Sous-système arrangeur automatique, côté moteur (tourne sur ce Pi, à côté
de setBfree).

- `engine/` — moteur temps réel C++ (détection d'accords, bibliothèque de
  styles, séquenceur, humanisation, métronome, contrôle OSC...). Voir
  `engine/README.md` pour la structure des modules et la compilation.
- `styles/` — bibliothèque de styles (patterns MIDI + métadonnées), lue par
  `engine/` au runtime et par `scripts/generate_styles_catalog.py` (à la
  racine du projet) pour produire le catalogue transmis au dashboard.
