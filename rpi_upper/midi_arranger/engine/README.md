# engine/

Moteur temps réel C++ de l'arrangeur automatique (tourne sur `rpi_upper`,
à côté de setBfree). Auto-suffisant : peut se compiler et se tester
indépendamment du reste du projet.

## Modules (`libs/`)

| Module | Rôle |
|---|---|
| `chord_detector` | Détection d'accord temps réel (clavier inférieur) : `NoteHoldTracker` (stabilisation, sustain_mode), réconciliation entre les deux claviers (`reconcile_chord`) |
| `midi_io` | E/S MIDI temps réel (ALSA) + routage vers le détecteur d'accords |
| `metronome` | Métronome autonome (3/4, 4/4), mutuellement exclusif avec l'arrangeur |
| `osc_control` | Serveur OSC (commandes dashboard) + envoi de statut |
| `style_orchestrator` | Moteur de lecture : changement de section aligné sur la mesure, file d'attente des Fill/Intro/Ending, déclenchement des notes suivant l'accord détecté |
| `section_navigation` | Résolution des noms de section (`find_section_by_letter`, `find_transition_fill`, `find_section_by_prefix`) -- gère les conventions de nommage Yamaha (repli sur la variante non lettrée pour "A", repli sur le Fill "sur place" si aucun Fill de transition dédié) |
| `style_overrides` | Correction manuelle d'instrument par style, via `style_meta.json` (voir `rpi_upper/midi_arranger/styles/<Style>/style_meta.json`) |

`third_party/cadenza_core` (vendorisé, GPLv3 -- voir son propre
`README.md`) fournit `StyParser` (lecture des fichiers `.sty`/`.prs`
Yamaha au format SFF) et les structures de données `Style`/`Section`/
`Part` sur lesquelles s'appuient tous les modules ci-dessus. Fournit
aussi l'outil `sty-to-cstyle`, utilisé par
`scripts/generate_styles_catalog.py` pour produire le catalogue transmis
au dashboard.

`app/` assemble ces modules en exécutable réel (`arranger_engine`).
`tools/chord_detector_replay` est un utilitaire CLI qui valide le
détecteur d'accords contre un corpus de cas de test texte, sans matériel
MIDI ni interface graphique.

## Build (desktop, développement)

```
cmake --preset desktop-debug
cmake --build --preset desktop-debug
ctest --preset desktop-debug
```

Chaque bibliothèque sous `libs/<module>/` a ses propres tests exécutables
indépendamment : `ctest -R style_orchestrator` par exemple.

## Déploiement RPi5

Voir `rpi_upper/scripts/deploy_engine.sh` (à la racine du projet) --
synchronise le code source et compile nativement sur le RPi5 cible via
SSH (plus simple qu'une cross-compilation, le RPi5 est assez puissant
pour compiler ce projet).
