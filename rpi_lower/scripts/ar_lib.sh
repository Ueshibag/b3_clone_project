# ar_lib.sh
#
# Fonctions partagées par runar.sh et stopar.sh. Ce fichier doit être
# "sourcé", pas exécuté directement -- même convention que b3_lib.sh
# (rpi_upper/scripts/), en plus léger : un seul processus à gérer ici (le
# dashboard PySide6), pas de chaîne audio à orchestrer.
#
# This script has to be copied to /usr/local/bin on the Raspberry PI,
# alongside runar.sh and stopar.sh (voir deploy_ui.sh).
#
: "${HOME:?HOME has to be defined before sourcing ar_lib.sh}"

AR_LOG_DIR="$HOME/midi_arranger/logs"
AR_LOG_FILE="$AR_LOG_DIR/dashboard.log"

export AR_LOG_FILE
mkdir -p "$AR_LOG_DIR" 2>/dev/null

# log <message>
# Affiche un message horodaté sur stdout ET l'ajoute à AR_LOG_FILE.
log() {
    local ts
    ts="$(date '+%Y-%m-%d %H:%M:%S')"
    printf '%s BASH: %s\n' "$ts" "$1" | tee -a "$AR_LOG_FILE"
}

# process_alive <pid>
process_alive() {
    kill -0 "$1" 2>/dev/null
}

# wait_for_condition <description> <max_iterations> <sleep_interval_s> <commande...>
#
# Répète <commande...> jusqu'à ce qu'elle réussisse (code 0), en attendant
# <sleep_interval_s> secondes entre chaque essai, au maximum
# <max_iterations> fois. Échoue (et journalise) si la limite est atteinte
# sans succès.
wait_for_condition() {
    local description="$1" max_iterations="$2" sleep_interval="$3"
    shift 3
    local i=0
    while ! "$@"; do
        i=$((i + 1))
        if (( i >= max_iterations )); then
            log "ERROR: timeout while waiting for : $description"
            return 1
        fi
        sleep "$sleep_interval"
    done
    return 0
}

# kill_and_wait <label> <max_wait_s> <pgrep_flag: -x|-f> <motif>
#
# Envoie un signal d'arrêt normal (pkill avec <pgrep_flag>/<motif>),
# attend au maximum <max_wait_s> secondes que le processus disparaisse,
# puis force l'arrêt (SIGKILL) s'il n'a pas obéi. Renvoie 0 si le
# processus a bien disparu, 1 s'il est toujours présent même après le
# SIGKILL.
kill_and_wait() {
    local label="$1" max_wait_s="$2" pgrep_flag="$3" match="$4"
    local max_iter=$(( max_wait_s * 5 ))  # pas de 0.2 s

    if ! pgrep "$pgrep_flag" -- "$match" >/dev/null 2>&1; then
        log "$label : already stopped."
        return 0
    fi

    pkill "$pgrep_flag" -- "$match" 2>/dev/null

    local i=0
    while pgrep "$pgrep_flag" -- "$match" >/dev/null 2>&1; do
        i=$((i + 1))
        if (( i >= max_iter )); then
            log "WARNING: $label does not reply to regular stop, we force (SIGKILL)."
            pkill -9 "$pgrep_flag" -- "$match" 2>/dev/null
            sleep 0.3
            break
        fi
        sleep 0.2
    done

    if pgrep "$pgrep_flag" -- "$match" >/dev/null 2>&1; then
        log "ERROR: $label still active despite the SIGKILL."
        return 1
    fi

    log "$label stopped."
    return 0
}
