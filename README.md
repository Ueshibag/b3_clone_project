# b3_clone_project

Clone d'un orgue Hammond B3 : mécanique (FreeCAD), électronique (KiCad),
firmware (Arduino Due), et deux Raspberry Pi 5 pilotant le son (setBfree)
et un arrangeur automatique MIDI.

## Convention : fichiers générés vs fichiers protégés

Ce projet mélange du contenu que Claude peut régénérer/modifier librement et
du contenu écrit à la main qui ne doit **jamais** être écrasé par une
régénération. La règle est simple :

- **Tout dossier nommé `exports/` ou `docs/generated/` est intégralement
  régénérable.** Rien d'écrit à la main n'y vit jamais.
- **Tout le reste** (code source, scripts, configs, documentation de
  conception) est traité comme du contenu collaboratif : modifié de façon
  incrémentale, jamais regénéré intégralement d'un coup.
- **git est le vrai filet de sécurité** — chaque dossier de ce projet
  devrait être sous contrôle de version, pour que toute modification
  (la mienne ou la tienne) reste réversible.

## Organisation

```
freecad/          Conception mécanique (CAO)
kicad/             PCBs
firmware/          Firmware C++ (carte mère Arduino Due)

rpi_upper/         RPi #1 -- écran clavier supérieur
├── setbfree_config/  default.cfg, default.pgm (setBfree)
├── ui/               GUI presets de tirettes
├── midi_arranger/    Sous-système arrangeur, côté moteur (engine/ + styles/)
├── scripts/          Démarrage/arrêt setBfree, ttymidi, routage audio
├── config/           Config système de ce Pi (udev, réseau...)
└── docs/             Notes propres à ce Pi

rpi_lower/         RPi #2 -- écran clavier inférieur
├── midi_arranger/    Sous-système arrangeur, côté interface (ui/)
├── scripts/          Déploiement
├── config/           Config système de ce Pi
└── docs/             Notes propres à ce Pi

scripts/           Scripts transversaux (touchent les deux Pi)
docs/              Documentation transversale
├── architecture/     Vue d'ensemble matérielle/logicielle (à venir)
├── decisions/        Journal des décisions, niveau projet global (à venir)
├── midi_arranger/    Specs et décisions propres à l'arrangeur
└── generated/        ⚠️ Régénérable (arborescences, index...)
```

Voir le `README.md` de chaque dossier pour le détail de son contenu.
