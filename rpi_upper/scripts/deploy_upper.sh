#!/usr/bin/env bash
# Déploiement COMPLET du RPi upper -- tout ce qu'il faut pour faire tourner
# l'orgue (setBfree + arrangeur + GUI tirettes), pas seulement le moteur de
# l'arrangeur (voir deploy_engine.sh pour ça seul, plus rapide en itération).
#
# Couvre :
#   - midi_arranger/engine/ + styles/  (delegue a deploy_engine.sh)
#   - ui/ (b3_gui, GUI tirettes du clavier superieur)      -> ~/b3_clone/
#   - setbfree_config/ (default.cfg/default.pgm)           -> ~/.config/setBfree/
#   - scripts/*.sh (b3_lib.sh/runb3.sh/stopb3.sh)           -> /usr/local/bin/ (sudo)
#   - scripts/ttymidi (binaire ARM64 precompile)            -> /usr/local/bin/ (sudo)
#
# NE couvre PAS (volontairement, meme principe que rpi_lower/scripts/
# deploy_ui.sh) : config/ (autostart, cmdline.txt, config.txt,
# stopb3.service, rc.local) -- fichiers systeme/boot, a installer une
# seule fois a la main avec revue attentive (voir rpi_upper/config/
# README.md), jamais ecrases automatiquement par un script.
#
# Override ponctuel si besoin : RPI1_USER=xxx RPI1_HOST=x.x.x.x ./deploy_upper.sh
set -euo pipefail
RPI1_USER="${RPI1_USER:-pi}"
RPI1_HOST="${RPI1_HOST:-192.168.0.105}"
RPI1_TARGET="${RPI1_USER}@${RPI1_HOST}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
UPPER_DIR="$SCRIPT_DIR/.."

# --- 1. Moteur de l'arrangeur + styles (delegue, evite la duplication) -----
RPI1_USER="$RPI1_USER" RPI1_HOST="$RPI1_HOST" "$SCRIPT_DIR/deploy_engine.sh"

# --- 2. GUI tirettes (clavier superieur) -> ~/b3_clone/ ---------------------
# Cible exacte attendue par runb3.sh (voir B3_HOME="/home/pi/b3_clone",
# DASHBOARD_SCRIPT="$B3_HOME/b3_up_gui.py" et DASHBOARD_PYTHON="$B3_HOME/
# .venv/bin/python" -- ce dernier suppose un venv installe ici, cree
# ci-dessous). Dependances reelles (aucun requirements.txt n'existait avant
# -- deduites des imports de b3_up_gui.py/b3_up_controller.py/b3_gui/*.py) :
# PySide6, gpiozero, pyalsaaudio, mido. gpiozero a besoin d'un "pin
# factory" pour parler au GPIO reel -- sur RPi5 (puce RP1), SEUL lgpio
# fonctionne (l'ancien RPi.GPIO ne supporte pas ce Pi), et gpiozero ne
# l'installe pas automatiquement (backend optionnel, essaye au premier
# usage seulement -- constate par un crash BadPinFactory a l'usage, pas au
# chargement du module). lgpio n'a pas de wheel precompile pour toutes les
# versions de Python/architectures (constate : absent pour Python 3.13 sur
# ARM64) -- pip compile alors depuis les sources, ce qui necessite `swig`
# (paquet systeme, absent par defaut : `sudo apt install swig
# python3-dev`). Piege connu specifique a Debian Trixie (confirme par
# plusieurs sources et reproduit lors du premier deploiement reel) :
# meme avec swig installe, la compilation echoue au lien
# ("cannot find -llgpio") -- la bibliotheque C liblgpio elle-meme n'est
# PAS empaquetee sur Trixie (ni apt, ni construite par le paquet Python).
# Il faut la compiler a la main AVANT de reessayer `pip install lgpio` :
#   cd /tmp && wget http://abyz.me.uk/lg/lg.zip && unzip -o lg.zip && \
#     cd lg && make && sudo make install && sudo ldconfig
# (source officielle du projet lg, voir http://abyz.me.uk/lg/download.html)
# pyalsaaudio ET le backend rtmidi de mido
# (python-rtmidi, necessaire pour mido.open_output(virtual=True) -- aucun
# backend n'est choisi explicitement dans le code, donc c'est le defaut de
# mido qui s'applique) ont une extension native -- necessitent
# libasound2-dev installe au niveau systeme (deja requis par ailleurs pour
# compiler midi_io, l'engine C++ -- voir rpi_upper/midi_arranger/
# engine/libs/midi_io/CMakeLists.txt) ; le script ne l'installe pas
# lui-meme (necessiterait sudo apt, hors de portee d'un deploiement par
# simple utilisateur pi non-root pour l'installation de paquets systeme).
ssh "${RPI1_TARGET}" "mkdir -p ~/b3_clone"
rsync -av --exclude .venv --exclude __pycache__ --exclude .git \
    "$UPPER_DIR/ui/" "${RPI1_TARGET}:~/b3_clone/"
ssh "${RPI1_TARGET}" "cd ~/b3_clone && python3 -m venv .venv && \
    .venv/bin/pip install -r requirements.txt"

# --- 3. Config setBfree -> ~/.config/setBfree/ ------------------------------
# setBfree, lance sans argument par runb3.sh, cherche default.cfg/default.pgm
# a cet emplacement precis par defaut ($XDG_CONFIG_HOME/setBfree, repli sur
# $HOME/.config/setBfree -- voir setBfree(1)/setBfreeUI(1), confirme aupres
# de plusieurs sources : Arch/Debian/Ubuntu man pages).
ssh "${RPI1_TARGET}" "mkdir -p ~/.config/setBfree"
rsync -av "$UPPER_DIR/setbfree_config/default.cfg" "$UPPER_DIR/setbfree_config/default.pgm" \
    "${RPI1_TARGET}:~/.config/setBfree/"

# --- 4. Scripts de lancement/arret + ttymidi -> /usr/local/bin/ (sudo) ------
# Meme raison que le bloc equivalent de rpi_lower/scripts/deploy_ui.sh :
# invoques par rc.local au demarrage et par un service systemd a
# l'extinction, qui n'ont aucune notion de l'emplacement du depot clone --
# il leur faut un chemin absolu stable. Suppose un sudo sans mot de passe
# deja configure pour l'utilisateur pi (meme hypothese que cote rpi_lower).
REMOTE_TMP="/tmp/b3_scripts_deploy.$$"
ssh "${RPI1_TARGET}" "mkdir -p $REMOTE_TMP"
rsync -av "$SCRIPT_DIR/b3_lib.sh" "$SCRIPT_DIR/runb3.sh" "$SCRIPT_DIR/stopb3.sh" "$SCRIPT_DIR/ttymidi" \
    "${RPI1_TARGET}:$REMOTE_TMP/"
ssh "${RPI1_TARGET}" "sudo cp $REMOTE_TMP/b3_lib.sh $REMOTE_TMP/runb3.sh $REMOTE_TMP/stopb3.sh $REMOTE_TMP/ttymidi /usr/local/bin/ && \
    sudo chmod +x /usr/local/bin/runb3.sh /usr/local/bin/stopb3.sh /usr/local/bin/ttymidi && \
    rm -rf $REMOTE_TMP"

echo "Déploiement complet du RPi upper terminé."
