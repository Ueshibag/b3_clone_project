# Contexte : projet de clone d'orgue Hammond B3

Document de reprise pour une nouvelle conversation — colle ce document en
début de conversation, puis ajoute la description du nouveau problème et
les fichiers concernés.

## Vue d'ensemble du projet

Clone d'un orgue Hammond B3 : mécanique (FreeCAD), électronique (KiCad),
firmware (Arduino Due pour la carte mère + pédalier), et **deux Raspberry
Pi 5** :
- **RPi upper** (près du clavier supérieur) : setBfree (émulateur d'orgue),
  l'arrangeur automatique (moteur C++), FluidSynth (synthé pour les
  instruments d'accompagnement), GUI de presets de tirettes.
- **RPi lower** (près du clavier inférieur) : dashboard PySide6 de contrôle
  de l'arrangeur (rythme, tempo, style, volumes, accord détecté en temps réel).

Toute l'arborescence vit sous `b3_clone_project/` (dépôt git déjà initialisé
côté utilisateur, avec `.gitignore`).

## Architecture de l'arrangeur MIDI (le cœur technique)

### Moteur C++ (`rpi_upper/midi_arranger/engine/`)

10 modules sous `libs/`, ~159 tests, assemblés dans `app/src/main.cpp` :
`chord_detector`, `style_library`, `voicing_engine`, `pattern_sequencer`,
`humanize_engine`, `transport_fsm`, `midi_io`, `metronome`, `osc_control`,
`audio_bridge`.

Points de conception clés :
- **Détection d'accord sur les DEUX claviers manuels** (upper ET lower) —
  spécification corrigée en cours de route : une partition peut avoir les
  accords sur n'importe lequel des deux claviers (parfois main gauche =
  basse sur lower + accords main droite sur upper, parfois l'inverse).
  Deux `NoteHoldTracker` indépendants, réconciliés par
  `chord_detector::reconcile_chord()` (`libs/chord_detector/include/chord_detector/dual_keyboard.hpp`)
  — score de confiance (seuil 0.6), upper départage une égalité stricte.
  Le pédalier NE participe PAS à la détection d'accord (décision actée).
- **Canaux MIDI 0-indexés** (0-15), pas la convention d'affichage 1-16.
- **Changement de style à chaud** supporté via OSC (`SelectStyleCommand`) —
  `style`/`sequencer`/`transport` sont des `unique_ptr` remplacés ensemble
  sous mutex, jamais mutés en place.
- **Arrangeur et métronome mutuellement exclusifs** — bascule différée au
  prochain début de mesure, au même tempo, coupure nette (pas d'ending) côté
  arrangeur.
- Volume général + volume par instrument (`SetMasterVolumeCommand`).
- **Chaîne de rendu protégée par un seul mutex** (`SharedState::mutex`) —
  tout ce qui déréférence `style`/`sequencer`/`transport` (dans la boucle
  temps réel ET dans le handler OSC) doit tenir ce verrou, sinon le thread
  OSC (changement de style) et la boucle principale peuvent se marcher dessus.
- **Statuts envoyés au dashboard uniquement quand ils changent réellement** —
  plusieurs bugs corrigés où un état "figé" (LED, section, accord) restait
  affiché indéfiniment après l'arrêt de l'arrangeur faute d'envoi explicite
  de l'état "rien" (ex. `send_current_beat(-1)` pour éteindre les 4 LEDs,
  chaîne vide pour la section/l'accord).
- L'accord affiché au dashboard reflète UNIQUEMENT un accord réellement tenu
  au clavier (`chord_held`), jamais l'accord de secours interne
  (`default_chord`, Do majeur) utilisé pour que basse/batterie démarrent
  avant toute détection réelle.

CLI de `arranger_engine` :
```
arranger_engine --style <dossier_style> --lower-channel <n> --upper-channel <n>
    [--osc-port 9000] [--status-host <ip>] [--status-port 9001]
```
`--upper-channel` est obligatoire (refus explicite si absent).

### Dashboard PySide6 (`rpi_lower/midi_arranger/ui/`)

GUI vintage Hammond B3 (LEDs à relief, boutons ivoire biseautés, afficheurs
7-segments POUR LE NUMÉRIQUE uniquement — tempo, volumes — et **matrice à
points 5x7** pour le texte libre — style/famille, section en cours, accord
détecté — car le 7-segments ne peut pas représenter `#`, `/`, `b` bémol, ni
un vrai "M").

- `main_window.py` — 3 panneaux : RYTHME—TEMPO, STYLE, ARRANGER—VOLUME.
  Hauteurs des 3 panneaux **verrouillées** (`setFixedHeight`, calculées pour
  le pire cas — nombre max d'instruments dans le catalogue) pour ne jamais
  changer de taille au changement de style.
- `osc_client.py` — client OSC (QObject + Signal Qt pour la réception,
  thread-safe automatiquement).
- `vintage/dot_matrix.py` — matrice à points, alphabet incluant les
  symboles d'accords.
- `main.py` — CLI (`--engine-host`, `--engine-port`, `--listen-port`),
  utilise `showFullScreen()` sur Pi réel (pas juste `resize()+show()`,
  sinon troncature verticale par les décorations de fenêtre).
- Catalogue de styles chargé depuis `styles_catalog.json` (régénéré par
  `scripts/generate_styles_catalog.py`, jamais modifié à la main).

## Déploiement

- IP statiques : WiFi domestique (desktop → chaque Pi, pour déploiement) et
  câble ethernet direct dédié entre les deux Pi (pour l'OSC temps réel,
  IPs différentes, sous-réseau séparé).
- `rpi_upper/scripts/deploy_engine.sh` / `rpi_lower/scripts/deploy_ui.sh` —
  rsync + build natif via SSH (pas de cross-compilation, le RPi5 compile
  lui-même).
- `scripts/generate_styles_catalog.py` doit tourner AVANT `deploy_ui.sh`
  (le catalogue est embarqué dans le dashboard déployé).

## Démarrage sur le Pi upper (`runb3.sh` / `stopb3.sh` / `b3_lib.sh`)

Scripts bash matures fournis par l'utilisateur (pas générés par Claude au
départ), maintenant enrichis pour orchestrer aussi l'arrangeur. Séquence :
ttymidi (pont série→ALSA pour la carte mère) → setBfree → arranger_engine →
FluidSynth → connexions `pw-link` → dashboard upper (presets de tirettes).

### Routage audio/MIDI final (important, a été corrigé une fois)

```
Carte mère MIDI out ──┬──> setBfree MIDI in       (jeu live → son d'orgue)
                       └──> arranger_engine MIDI in (détection d'accord)

Pédalier MIDI out ────────> setBfree MIDI in       (SEUL, pas l'arrangeur)

arranger_engine MIDI out ─> FluidSynth MIDI in     (PAS setBfree : setBfree
                                                     n'émule qu'un orgue,
                                                     ne sait pas rendre
                                                     basse/batterie/piano/
                                                     guitare/cordes)

setBfree audio out (L/R) ─> system audio (L/R)
FluidSynth audio out (L/R)─> system audio (L/R)    (les deux se melangent
                                                     nativement au sink)
```

### Pièges PipeWire découverts empiriquement sur CE Pi (à ne pas re-déduire)

- Le pont `Midi-Bridge:` (ALSA-seq bridgé dans PipeWire) **concatène**
  client+port **sans séparateur** : `arranger_enginearranger_in`, pas
  `arranger_engine:arranger_in`. Différent des vrais clients JACK natifs
  (via `pw-jack`) qui gardent `:` (ex. `setBfree:midi_in`,
  `fluidsynth:left`). → utiliser des motifs de recherche (`pw_resolve_*`)
  sur le SUFFIXE distinctif seul, jamais en supposant un séparateur.
- Le pilote `-a alsa` de FluidSynth ne crée **aucun** nœud visible dans le
  graphe PipeWire sur ce système — utiliser `-a jack` enveloppé dans
  `pw-jack` (même technique que setBfree, déjà prouvée).
- FluidSynth avec `-i` (pas de shell interactif) **seul** s'initialise puis
  se termine immédiatement (code 0, aucune erreur) — `-s` (mode serveur)
  est nécessaire pour qu'il reste actif en arrière-plan, même si on n'utilise
  jamais son serveur de commandes à distance.
- Raspberry Pi OS installe un **service systemd `fluidsynth.service`**
  activé par défaut en **scope global** (pas juste utilisateur), qui lance
  sa propre instance avec sa propre soundfont. Entre en conflit silencieux
  avec toute instance lancée manuellement/par script. Doit être désactivé
  avec `sudo systemctl --global disable fluidsynth.service` (désactiver en
  scope utilisateur seul ne suffit pas).
- `-o midi.alsa_seq.id=...` **n'affecte pas** le nom visible via `pw-link`
  sur FluidSynth 2.4.4 sur ce système, malgré la documentation.
- `setup_pipewire_routing.sh` (ancien brouillon jamais terminé) a été
  supprimé — tout est maintenant dans `runb3.sh`.

### Soundfont

**GeneralUser GS** choisi pour valider l'architecture (léger, ~30 Mo,
licence claire, bon équilibre pour du temps réel sur Pi). Téléchargé depuis
`https://raw.githubusercontent.com/mrbumpy409/GeneralUser-GS/main/GeneralUser-GS.sf2`.
Amélioration future envisagée : soundfonts spécialisés par instrument
(plutôt qu'un seul banc GM généraliste) pour un rendu plus réaliste —
FluidSynth peut charger plusieurs soundfonts et assigner un banc par canal.

## État actuel

**Chaîne complète vérifiée fonctionnelle de bout en bout** : dashboard ↔
moteur (OSC bidirectionnel), setBfree, arrangeur, FluidSynth, toutes les
connexions `pw-link`, sur le vrai matériel.

## Suggestions faites mais pas encore implémentées

- Détection proactive du conflit systemd fluidsynth dans `runb3.sh` (message
  d'erreur explicite plutôt que timeout cryptique).
- Surveillance/redémarrage après crash pour un usage en concert (rien
  actuellement ne surveille les processus après leur démarrage initial).
- Documenter les pièges PipeWire ci-dessus dans un fichier dédié du dépôt
  (ce document en est un premier jet).

## Conventions établies

- `exports/` et `docs/generated/` sont intégralement régénérables, jamais
  rien à la main dedans. Tout le reste est protégé (git + commits
  incrémentaux après chaque changement).
- Discipline de vérification systématique (compiler + tester + mesurer,
  jamais supposer) — plusieurs bugs réels n'ont été trouvés QUE par mesure
  empirique (hauteurs de panneaux, alignements au pixel, comportement réel
  de PipeWire sur ce Pi précis).

## Emplacements clés dans l'archive `b3_clone_project.tar.gz`

```
rpi_upper/midi_arranger/engine/       moteur C++
rpi_upper/midi_arranger/styles/       bibliothèque de styles
rpi_upper/scripts/{runb3,stopb3,b3_lib,deploy_engine}.sh
rpi_lower/midi_arranger/ui/           dashboard PySide6
rpi_lower/scripts/deploy_ui.sh
scripts/generate_styles_catalog.py
docs/midi_arranger/                   specs, décisions, architecture
```
