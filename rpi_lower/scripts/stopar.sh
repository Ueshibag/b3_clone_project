#!/bin/bash
# stopar
#
# Arrête proprement le dashboard lancé par runar.sh, avec escalade vers
# SIGKILL si besoin (voir kill_and_wait dans ar_lib.sh).
#
# This script has to be copied to /usr/local/bin on the Raspberry PI,
# alongside ar_lib.sh and runar.sh (voir deploy_ui.sh). Invoqué
# automatiquement à l'extinction par stopar.service (rpi_lower/config/).
#
set -u

export HOME="/home/pi"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$SCRIPT_DIR/ar_lib.sh"

log "=== stopar: stopping ==="

# Filtré par ligne de commande (-f), pas par nom de process (-x "python") :
# le binaire peut s'appeler "python" ou "python3" selon l'environnement, et
# un -x "python" tuerait n'importe quel AUTRE process Python en cours sur ce
# Pi -- même précaution que stopb3.sh (rpi_upper) pour son propre dashboard.
kill_and_wait "Python dashboard" 5 -f "dashboard_ui.main"
status=$?

if [ "$status" -eq 0 ]; then
    log "=== stopar: everything was stopped successfully ==="
else
    log "=== stopar: completed with at least one failure (see above) ==="
fi

exit "$status"
