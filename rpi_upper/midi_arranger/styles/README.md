# rpi_upper/midi_arranger/styles/

Bibliothèque de styles pour l'arrangeur : un dossier par style, chacun avec
un `style.json` (métadonnées, sections, instruments) et ses patterns MIDI +
`roles.json` associés.

Un style doit avoir un champ `"family"` dans son `style.json` pour
apparaître dans le catalogue transmis au dashboard (voir
`scripts/generate_styles_catalog.py` à la racine du projet) — sinon il est
traité comme un style de test/démo et silencieusement ignoré du catalogue
(avertissement affiché lors de la génération).

Familles actuelles : **Blues & Soul** (`Chicago12bar`, `BarryDisco`).
