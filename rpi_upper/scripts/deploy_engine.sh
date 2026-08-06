#!/usr/bin/env bash
# Synchronise le code source de l'arrangeur (moteur C++) vers le RPi5 #1
# et build nativement dessus. À lancer depuis rpi_upper/scripts/.
set -euo pipefail
RPI1_HOST="${RPI1_HOST:-rpi1-organ.local}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ENGINE_DIR="$SCRIPT_DIR/../midi_arranger/engine"

rsync -av --exclude build --exclude .git "$ENGINE_DIR/" "${RPI1_HOST}:~/midi_arranger/engine/"
ssh "${RPI1_HOST}" "cd ~/midi_arranger/engine && cmake --preset rpi5-release && cmake --build --preset rpi5-release"
