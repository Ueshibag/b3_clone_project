#!/usr/bin/env bash
# Déploiement COMPLET du RPi lower -- rôle équivalent à
# rpi_upper/scripts/deploy_upper.sh, mais la structure de ce Pi est plus
# simple (un seul GUI, pas d'équivalent setbfree_config/) : deploy_ui.sh
# couvrait déjà tout ce qui existe cote applicatif. Ce script existe pour
# la symetrie de nommage (un point d'entree "deploy_<pi>.sh" par Pi,
# facile a retrouver) et pour documenter ici, au meme endroit, ce qui
# reste volontairement hors de son perimetre -- pret a absorber une
# future etape si rpi_lower gagne un jour une structure aussi riche que
# rpi_upper (voir deploy_upper.sh pour un exemple : GUI + config moteur
# externe + scripts systeme, en plus du sync applicatif de base).
#
# Couvre (delegue integralement a deploy_ui.sh) :
#   - midi_arranger/ui/ (dashboard PySide6)         -> ~/midi_arranger/ui/
#   - venv Python + dependances (pip install -e .[dev])
#   - scripts/ar_lib.sh, runar.sh, stopar.sh         -> /usr/local/bin/ (sudo)
#
# NE couvre PAS (volontairement, meme principe que deploy_upper.sh) :
# config/stopar.service et scripts/rc.local -- installation systeme, a
# faire une seule fois a la main avec revue attentive (voir
# rpi_lower/config/README.md, section "Installation système"), jamais
# ecrases automatiquement par un script.
#
# Override ponctuel si besoin : RPI2_USER=xxx RPI2_HOST=x.x.x.x ./deploy_lower.sh
set -euo pipefail
RPI2_USER="${RPI2_USER:-pi}"
RPI2_HOST="${RPI2_HOST:-192.168.0.107}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

RPI2_USER="$RPI2_USER" RPI2_HOST="$RPI2_HOST" "$SCRIPT_DIR/deploy_ui.sh"

echo "Déploiement complet du RPi lower terminé."
