# rpi_upper/

RPi 5 #1, avec son écran, placé près du clavier supérieur. Fait tourner
setBfree (moteur sonore de l'orgue) et le moteur C++ de l'arrangeur
automatique. Son écran affiche les presets de tirettes.

- `setbfree_config/` — `default.cfg` et `default.pgm` (config setBfree)
- `ui/` — GUI PySide6 des presets de tirettes
- `midi_arranger/` — sous-système arrangeur, côté moteur (`engine/` + `styles/`)
- `scripts/` — démarrage/arrêt setBfree, ttymidi, routage audio, déploiement
- `config/` — configuration système de ce Pi (udev, réseau...)
- `docs/` — notes propres à ce Pi (IP, particularités matérielles...)
