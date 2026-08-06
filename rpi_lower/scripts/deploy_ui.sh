#!/usr/bin/env bash
# Synchronise le GUI dashboard (rythme/arrangeur) vers le RPi5 #2 et installe
# ses dépendances Python. À lancer depuis rpi_lower/scripts/.
set -euo pipefail
RPI2_HOST="${RPI2_HOST:-rpi2-dashboard.local}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
UI_DIR="$SCRIPT_DIR/../midi_arranger/ui"

rsync -av --exclude .venv --exclude .git --exclude __pycache__ "$UI_DIR/" "${RPI2_HOST}:~/midi_arranger/ui/"
ssh "${RPI2_HOST}" "cd ~/midi_arranger/ui && python3 -m venv .venv && .venv/bin/pip install -e .[dev]"
