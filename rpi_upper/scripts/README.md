# rpi_upper/scripts/

This Pi specific scripts :

- `deploy_upper.sh` — déploiement COMPLET (moteur arrangeur + styles + GUI
   tirettes + config setBfree + scripts de lancement) -- à utiliser pour un
   premier déploiement ou après un changement touchant plusieurs de ces
   parties.

- `deploy_engine.sh` — syncs `midi_arranger/engine/` towards the upper Pi
   and builds natively on it (moteur seul, plus rapide en itération --
   utilisé en interne par `deploy_upper.sh`)

- `b3_lib.sh` — library of functions used by runb3.sh and stopb3.sh

- `runb3.sh` — launches setBfree, FluidSynth, ttymidi, dashboard and uses PipeWire
   to connect software elements

- `stopb3.sh` — kills all processes created by runb3.sh

- `ttymidi` — binaire ARM64 précompilé (pont MIDI série <-> ALSA pour la
   carte mère Arduino Due), déployé par `deploy_upper.sh` vers
   `/usr/local/bin/ttymidi`

