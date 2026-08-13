# rpi_upper/scripts/

This Pi specific scripts :

- `deploy_engine.sh` — syncs `midi_arranger/engine/` towards the upper Pi
   and builds natively on it

- `b3_lib.sh` — library of functions used by runb3.sh and stopb3.sh

- `runb3.sh` — launches setBfree, FluidSynth, ttymidi, dashboard and uses PipeWire
   to connect software elements

- `stopb3.sh` — kills all processes created by runb3.sh

