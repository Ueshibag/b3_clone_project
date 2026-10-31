#!/bin/bash
# runar
#
# Lance le dashboard PySide6 de contrôle de l'arrangeur (RPi lower). Voir
# stopar.sh pour l'arrêt propre, ar_lib.sh pour les fonctions partagées.
#
# This script has to be copied to /usr/local/bin on the Raspberry PI,
# alongside ar_lib.sh and stopar.sh (voir deploy_ui.sh).
#
set -u

export HOME="/home/pi"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$SCRIPT_DIR/ar_lib.sh"

# Rotation du log : on garde les LOG_KEEP derniers demarrages (fichier.1 = le
# precedent, fichier.2 = celui d'avant...) au lieu de les accumuler dans un
# seul fichier. Le log courant repart vide a chaque lancement. A faire avant
# le premier appel a log(), qui ecrit dans AR_LOG_FILE.
LOG_KEEP=5
rotate_log() {
    local f="$1" i
    if [ -s "$f" ]; then
        for ((i = LOG_KEEP - 1; i >= 1; i--)); do
            [ -f "$f.$i" ] && mv -f "$f.$i" "$f.$((i + 1))"
        done
        mv -f "$f" "$f.1"
    fi
    : > "$f"
}
rotate_log "$AR_LOG_FILE"

UI_DIR="$HOME/midi_arranger/ui"
DASHBOARD_PYTHON="$UI_DIR/.venv/bin/python"

# IP du RPi upper (moteur) sur le LIEN ETHERNET DIRECT entre les deux Pi
# (PAS l'IP WiFi/LAN utilisee pour SSH -- voir --help de dashboard_ui.main
# et le commentaire equivalent de ARRANGER_STATUS_HOST dans
# rpi_upper/scripts/runb3.sh, qui documente deja l'IP du Pi lower sur ce
# meme lien). Sans cet argument, dashboard_ui.main utilisait son defaut
# 127.0.0.1 -- le dashboard s'envoyait alors ses propres commandes a
# lui-meme, qui n'arrivaient jamais au moteur (bug reel trouve sur
# materiel : START ne faisait absolument rien, silencieusement, aucune
# commande jamais recue cote moteur malgre un systeme par ailleurs
# correctement configure).
ENGINE_HOST="192.168.10.105"

log "=== runar: startup ==="

if [ ! -x "$DASHBOARD_PYTHON" ]; then
    log "ERROR: $DASHBOARD_PYTHON introuvable ou non exécutable -- as-tu lancé deploy_ui.sh au moins une fois ?"
    exit 1
fi

# Si un dashboard tourne déjà (lancement précédent mal arrêté), on l'arrête
# proprement avant d'en relancer un -- deux instances simultanées se
# disputeraient le même port OSC en écoute.
if pgrep -f "dashboard_ui.main" >/dev/null 2>&1; then
    log "Un dashboard tourne déjà -- arrêt avant relance (voir stopar.sh)."
    kill_and_wait "Python dashboard" 5 -f "dashboard_ui.main" || {
        log "ERROR: impossible d'arrêter l'instance précédente, abandon."
        exit 1
    }
fi

cd "$UI_DIR"
"$DASHBOARD_PYTHON" -m dashboard_ui.main --engine-host "$ENGINE_HOST" >> "$AR_LOG_FILE" 2>&1 &
DASHBOARD_PID=$!

wait_for_condition "Python dashboard (PID $DASHBOARD_PID)" 25 0.2 process_alive "$DASHBOARD_PID" || {
    log "ERROR: le dashboard n'a pas démarré -- voir $AR_LOG_FILE pour le détail."
    exit 1
}
log "Python dashboard : OK (PID $DASHBOARD_PID)"

log "=== runar: completed successfully ==="
exit 0
