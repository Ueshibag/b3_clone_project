#!/usr/bin/env bash
# Synchronise le GUI dashboard (rythme/arrangeur) vers le RPi lower et
# installe ses dépendances Python (via SSH, clé déjà en place). À lancer
# depuis rpi_lower/scripts/.
#
# Override ponctuel si besoin : RPI2_USER=xxx RPI2_HOST=x.x.x.x ./deploy_ui.sh
set -euo pipefail
RPI2_USER="${RPI2_USER:-pi}"
RPI2_HOST="${RPI2_HOST:-192.168.0.107}"
RPI2_TARGET="${RPI2_USER}@${RPI2_HOST}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
UI_DIR="$SCRIPT_DIR/../midi_arranger/ui"

# rsync ne cree pas plusieurs niveaux de dossiers manquants cote distant --
# necessaire au tout premier deploiement sur un Pi vierge.
ssh "${RPI2_TARGET}" "mkdir -p ~/midi_arranger/ui"

rsync -av --exclude .venv --exclude .git --exclude __pycache__ --exclude .pytest_cache \
    "$UI_DIR/" "${RPI2_TARGET}:~/midi_arranger/ui/"
ssh "${RPI2_TARGET}" "cd ~/midi_arranger/ui && python3 -m venv .venv && .venv/bin/pip install -e .[dev]"
