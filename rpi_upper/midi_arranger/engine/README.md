# engine/

Moteur temps réel C++ de l'arrangeur automatique (tourne sur `rpi_upper`,
à côté de setBfree). Auto-suffisant : peut se compiler et se tester
indépendamment du reste du projet.

## Modules (`libs/`)

Les 10 modules sont conçus, implémentés et testés (150 tests, 100% de
réussite, zéro avertissement `-Wall -Wextra`) :

| Module | Rôle |
|---|---|
| `chord_detector` | Détection d'accord temps réel (clavier inférieur), sustain_mode |
| `style_library` | Chargement des styles (style.json + patterns MIDI/roles.json) |
| `voicing_engine` | Calcul des voicings piano/guitare/cordes selon l'accord détecté |
| `pattern_sequencer` | Rendu d'un pattern en flux MIDI horodaté, volume par instrument + général |
| `humanize_engine` | Humanisation (jitter, gratté, ghost notes...) |
| `transport_fsm` | Séquencement start/stop/fill/break synchronisé sur la mesure |
| `midi_io` | E/S MIDI temps réel (ALSA seq) + routage vers le détecteur d'accords |
| `metronome` | Métronome autonome (3/4, 4/4), mutuellement exclusif avec l'arrangeur |
| `osc_control` | Serveur OSC (commandes dashboard) + envoi de statut |
| `audio_bridge` | Program Change + planification temps réel Note On/Off vers le synthé |

`app/` assemble les 10 modules en exécutable réel (`arranger_engine`).
`tools/` contient des utilitaires CLI de diagnostic (validation de style,
lecture hors-ligne, rejeu du détecteur d'accords).

## Build (desktop, développement)

```
cmake --preset desktop-debug
cmake --build --preset desktop-debug
ctest --preset desktop-debug
```

Chaque bibliothèque sous `libs/<module>/` a ses propres tests exécutables
indépendamment : `ctest -R chord_detector` par exemple.

## Déploiement RPi5

Voir `rpi_upper/scripts/deploy_engine.sh` (à la racine du projet). Le build
final tourne nativement sur le RPi5 cible via rsync+ssh (plus simple qu'une
cross-compilation, le RPi5 est assez puissant pour compiler ce projet).
