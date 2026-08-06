# Dépendances tierces

Toutes choisies pour être disponibles de façon identique sur desktop Linux
(dev) et RPi5 / Raspberry Pi OS (cible), via apt ou FetchContent CMake :

| Dépendance      | Usage                          | Provenance                          |
|-----------------|----------------------------------|--------------------------------------|
| nlohmann_json   | parsing JSON (styles, config)  | FetchContent (header-only)          |
| googletest      | tests unitaires                | FetchContent                        |
| liblo           | client/serveur OSC             | apt (`liblo-dev`), identique desktop/RPi |
| ALSA / PipeWire | E/S MIDI, routage audio        | apt (`libasound2-dev`, `libpipewire-0.3-dev`) |
| FluidSynth      | synthèse audio accompagnement  | apt (`libfluidsynth-dev`)           |
| libsmf (ou équivalent maison) | lecture/écriture fichiers .mid pour les patterns | à trancher : lib existante vs parseur MIDI minimal écrit pour ce projet |

Aucune dépendance ne nécessite de cross-compilation : build natif possible
sur le RPi5 (voir scripts/deploy_engine_to_rpi1.sh).
