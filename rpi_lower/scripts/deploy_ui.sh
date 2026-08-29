#!/usr/bin/env bash
# Synchronise le GUI dashboard (rythme/arrangeur) et les scripts de
# lancement/arrêt (runar.sh/stopar.sh/ar_lib.sh) vers le RPi lower, et
# installe les dépendances Python du dashboard (via SSH, clé déjà en
# place). À lancer depuis rpi_lower/scripts/.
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

# ar_lib.sh/runar.sh/stopar.sh doivent rester ensemble, dans le meme
# repertoire (runar.sh/stopar.sh sourcent ar_lib.sh via un chemin relatif a
# leur propre emplacement) -- deployes dans /usr/local/bin, comme
# b3_lib.sh/runb3.sh/stopb3.sh sur le RPi upper (voir rpi_upper/scripts/
# rc.local et rpi_upper/config/stopb3.service : ces scripts sont invoques
# par rc.local au demarrage et par un service systemd a l'extinction, qui
# n'ont aucune notion de l'emplacement du depot clone -- il leur faut un
# chemin absolu stable). /usr/local/bin appartient a root : on passe par un
# repertoire temporaire cote distant, puis un sudo cp -- suppose un sudo
# sans mot de passe deja configure pour l'utilisateur pi (meme hypothese
# implicite que pour rpi_upper).
REMOTE_TMP="/tmp/ar_scripts_deploy.$$"
ssh "${RPI2_TARGET}" "mkdir -p $REMOTE_TMP"
rsync -av "$SCRIPT_DIR/ar_lib.sh" "$SCRIPT_DIR/runar.sh" "$SCRIPT_DIR/stopar.sh" \
    "${RPI2_TARGET}:$REMOTE_TMP/"
ssh "${RPI2_TARGET}" "sudo cp $REMOTE_TMP/ar_lib.sh $REMOTE_TMP/runar.sh $REMOTE_TMP/stopar.sh /usr/local/bin/ && \
    sudo chmod +x /usr/local/bin/runar.sh /usr/local/bin/stopar.sh && \
    rm -rf $REMOTE_TMP"

