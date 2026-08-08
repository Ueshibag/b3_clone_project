#!/usr/bin/env bash
# Synchronise le code source de l'arrangeur (moteur C++) vers le RPi upper
# et build nativement dessus (via SSH, clé déjà en place). À lancer depuis
# rpi_upper/scripts/.
#
# Override ponctuel si besoin : RPI1_USER=xxx RPI1_HOST=x.x.x.x ./deploy_engine.sh
set -euo pipefail
RPI1_USER="${RPI1_USER:-pi}"
RPI1_HOST="${RPI1_HOST:-192.168.0.105}"
RPI1_TARGET="${RPI1_USER}@${RPI1_HOST}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ENGINE_DIR="$SCRIPT_DIR/../midi_arranger/engine"

rsync -av --exclude build --exclude .git "$ENGINE_DIR/" "${RPI1_TARGET}:~/midi_arranger/engine/"
ssh "${RPI1_TARGET}" "cd ~/midi_arranger/engine && cmake --preset rpi5-release && cmake --build --preset rpi5-release"
