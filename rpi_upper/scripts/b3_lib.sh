# b3_lib.sh
#
# Fonctions shared by runb3 and stopb3. This file has to be "sourced",
# not directly executed.
#
# This script has to be copied to /usr/local/bin on the Raspberry PI.
#
: "${HOME:?HOME has to be defined before sourcing b3_lib.sh}"

B3_LOG_DIR="$HOME/b3_clone/logs"
B3_LOG_FILE="$B3_LOG_DIR/b3_clone.log"
B3_IMG_DIR="$HOME/b3_clone/images"

export B3_LOG_FILE
mkdir -p "$B3_LOG_DIR" 2>/dev/null

# log <message>
# Displays a timestamped message on stdout AND adds it to B3_LOG_FILE.
# Useful in rc.local context since we have no terminal to see
# the printf on start -- one can read history afterwards with :
# tail -f "$B3_LOG_FILE"
log() {
    local ts
    ts="$(date '+%Y-%m-%d %H:%M:%S')"
    printf '%s BASH: %s\n' "$ts" "$1" | tee -a "$B3_LOG_FILE"
}

# device_exists <path>
device_exists() {
    [ -e "$1" ]
}

# process_alive <pid>
process_alive() {
    kill -0 "$1" 2>/dev/null
}

# alsa_port_exists <port_name>
alsa_port_exists() {
    aseqdump -l 2>/dev/null | grep -q -- "$1"
}

# resolve_alsa_port_address <port_name>
#
# Prints the "client:port" address (e.g. "20:0") of the first ALSA
# sequencer port whose listing line contains <port_name>, or nothing if
# not found. Resolving the numeric address ourselves (rather than passing
# the port name straight to `aseqdump -p`) avoids depending on whether
# the installed alsa-utils version supports name-based -p arguments.
resolve_alsa_port_address() {
    aseqdump -l 2>/dev/null | awk -v name="$1" '$0 ~ name { print $1; exit }'
}

# resolve_alsa_port_label <port_name>
#
# Prints the raw ALSA sequencer PORT LABEL (e.g. "Synth input port
# (2791:0)") of the first port belonging to the first client whose
# `aconnect -l` line contains <port_name>. NOT the same thing as
# pw_resolve_input_port/pw_resolve_output_port below, which return a
# PipeWire-formatted name (e.g. "Midi-Bridge:FLUID Synth (2791)Synth
# input port (2791:0) (playback)") suited for `pw-link`/`pw_connect`, but
# NOT accepted by BackupBandNoGui's own -SEQOUT/-SEQIN arguments, which
# expect the plain ALSA label instead -- two different namespaces for the
# same underlying port.
#
# Deliberately based on `aconnect -l`, NOT `aseqdump -l` (also used
# elsewhere in this file, e.g. resolve_alsa_port_address) : aseqdump only
# lists READABLE ports (its own purpose being to dump FROM a port), so a
# write-only INPUT port -- like FluidSynth's own MIDI input, exactly what
# we need to resolve here -- never appears there at all, confirmed
# empirically during this project (see docs/decisions.md). `aconnect -l`
# lists every port regardless of direction.
resolve_alsa_port_label() {
    local pattern="$1"
    aconnect -l 2>/dev/null | awk -v pat="$pattern" '
        /^client [0-9]+:/ { printing = (index($0, pat) > 0); next }
        printing && /^[[:space:]]+[0-9]+ /  { print; exit }
    ' | sed -E "s/^[[:space:]]*[0-9]+ .(.*).[[:space:]]*\$/\1/" | sed -E 's/[[:space:]]+$//'
}

# resolve_alsa_client_port_address <port_name>
#
# Prints the "client:port" ALSA sequencer address (e.g. "132:0") of the
# first port belonging to the first client whose `aconnect -l` line
# contains <port_name> -- same aconnect-based approach as
# resolve_alsa_port_label above (and for the same reason : a port that is
# itself a write-target, like aseqdump's own listening port or
# BackupBandNoGui's -SEQIN port, does not appear in `aseqdump -l`, unlike
# resolve_alsa_port_address, confirmed empirically during this project).
# Portable awk (no gawk-specific match() with capture array).
resolve_alsa_client_port_address() {
    local pattern="$1"
    aconnect -l 2>/dev/null | awk -v pat="$pattern" '
        /^client [0-9]+:/ {
            printing = (index($0, pat) > 0)
            if (printing) {
                n = split($0, parts, "[ :]+")
                client = parts[2]
            }
            next
        }
        printing && /^[[:space:]]+[0-9]+ / {
            n2 = split($0, parts2, " ")
            print client ":" parts2[1]
            exit
        }
    '
}

# wait_for_handshake_ack <port_name> <channel> <controller> <value> <timeout_s>
#
# Watches the given ALSA MIDI port (by name) for a Control Change event
# matching <channel>/<controller>/<value> -- the firmware's handshake
# acknowledgment (see send_handshake_ack() in b3_common.h/.cpp) -- for up
# to <timeout_s> seconds. Returns 0 as soon as it is seen, 1 on timeout
# or if the port address can't be resolved.
wait_for_handshake_ack() {
    local port_name="$1" channel="$2" controller="$3" value="$4" timeout_s="$5"
    local send_dev="$6" sync_byte="$7"
    local addr tmpfile dump_pid max_iter i found

    addr="$(resolve_alsa_port_address "$port_name")"
    if [ -z "$addr" ]; then
        log "  ERROR: cannot resolve the ALSA address of port $port_name."
        return 1
    else
        log "  ALSA address of port $port_name = $addr"
    fi

    tmpfile="$(mktemp)"
    # -oL forces line-buffered output even though stdout is redirected to a
    # file, so the ack line is written to disk as soon as it is received
    # instead of waiting for a full 4KB buffer (which a `kill` would never
    # trigger, leaving the file empty even though the ack was received).
    stdbuf -oL aseqdump -p "$addr" > "$tmpfile" 2>/dev/null &
    dump_pid=$!

    # Give aseqdump a moment to actually subscribe to the ALSA seq port
    # before we send the sync byte, to avoid a race where the firmware's
    # (fast) reply arrives before anyone is listening for it.
    sleep 0.3

    if ! stty 115200 -F "$send_dev" || ! printf '%s' "$sync_byte" > "$send_dev"; then
        log "  ERROR: failed to send sync byte over $send_dev."
        kill "$dump_pid" 2>/dev/null
        wait "$dump_pid" 2>/dev/null
        rm -f "$tmpfile"
        return 1
    else
        log "  $sync_byte sent over $send_dev" 
    fi

    max_iter=$(( timeout_s * 5 ))  # 0.2 second step
    i=0
    found=1
    while (( i < max_iter )); do
        if grep -qE "Control change[[:space:]]+${channel}, controller ${controller}, value ${value}" "$tmpfile" 2>/dev/null; then
            found=0
            break
        fi
        i=$((i + 1))
        sleep 0.2
    done

    kill "$dump_pid" 2>/dev/null
    wait "$dump_pid" 2>/dev/null
    rm -f "$tmpfile"
    return "$found"
}

# xserver_ready
#
# "best effort" verification that an X server replies on $DISPLAY.
# Useful because runb3 is triggered very soon on boot by rc.local,
# possibly before the graphical session is fully mounted.
# Starting qpwgraph/dashboard before X is ready would fail silently.
xserver_ready() {
    xset q >/dev/null 2>&1
}

# wait_for_condition <description> <max_iterations> <intervalle_s> <cmd...>
#
# Checks <cmd...> (one command or function, along with its arguments)
# every <intervalle_s> seconds, with <max_iterations> times.
# Returns 0 as soon as <cmd...> passes, or 1 (after error logging)
# if timeout occurs.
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
# Sends a regular stop signal (pkill avec <pgrep_flag>/<motif> -- for
# example -x "setBfree" for an exact process name, or -f "script.py"
# to filter out on the whole command line), waits maximum <max_wait_s>
# seconds for the process to disappear, then forces it to stop (SIGKILL
# if it did not obey. Returns 0 if the process did disappear, 1 if it is
# still présent even after the SIGKILL.
kill_and_wait() {
    local label="$1" max_wait_s="$2" pgrep_flag="$3" match="$4"
    local max_iter=$(( max_wait_s * 5 ))  # 0.2 s step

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

# ---------------------------------------------------------------------------
# Volume helpers (amixer)
# ---------------------------------------------------------------------------
# Un changement de volume ALSA brutal (mute -> niveau final en une seule
# commande) peut produire un "pop"/a-coup audible sur les HP connectes en
# sortie, en particulier juste apres la mise sous tension quand la chaine
# audio (setBfree, FluidSynth, connexions pw-link) n'est pas encore stable.
# Convention retenue dans runb3.sh : demarrer avec le volume au plancher
# (set_master_volume "$MASTER_VOLUME_FLOOR", appele TRES TOT, avant meme de
# lancer setBfree/FluidSynth -- toute l'initialisation se fait donc dans le
# silence ou presque), puis remonter PROGRESSIVEMENT au volume cible
# (ramp_master_volume) une fois toute la chaine audio confirmee etablie, en
# tout dernier -- pas l'inverse.

# set_master_volume <percent>
#
# Regle le volume ALSA "Master" au pourcentage donne, SANS progressivite --
# reserve au reglage du plancher de securite en tout debut de script, ou
# utilise en interne par ramp_master_volume ci-dessous. Pour tout changement
# de volume audible en cours de fonctionnement, utiliser ramp_master_volume,
# pas cette fonction directement.
#
# Respecte MASTER_VOLUME_CARD si definie (index ou nom de carte ALSA, passe
# a `amixer -c`) -- necessaire si plusieurs cartes son sont presentes et que
# "Master" existe sur plusieurs d'entre elles (verifier avec `aplay -l` puis
# `amixer -c <N> controls` sur le Pi cible).
set_master_volume() {
    local percent="$1"
    local card_opt=()
    [ -n "${MASTER_VOLUME_CARD:-}" ] && card_opt=(-c "$MASTER_VOLUME_CARD")
    amixer -q "${card_opt[@]}" sset Master "${percent}%" unmute 2>/dev/null
}

# ramp_master_volume <target_percent> [steps] [step_delay_s]
#
# Monte le volume ALSA "Master" PROGRESSIVEMENT depuis son niveau actuel
# jusqu'a <target_percent>, par petits paliers espaces de <step_delay_s>
# secondes (defaut : 20 paliers de 0.05s, soit ~1s au total) -- voir le
# commentaire de section ci-dessus pour le contexte (evite un a-coup brutal
# sur les HP). Si le volume actuel est deja au niveau cible ou au-dessus, le
# regle directement sans rampe (rien a lisser dans ce sens).
ramp_master_volume() {
    local target="$1" steps="${2:-20}" step_delay="${3:-0.05}"
    local card_opt=() current step_pct i
    [ -n "${MASTER_VOLUME_CARD:-}" ] && card_opt=(-c "$MASTER_VOLUME_CARD")

    current="$(amixer "${card_opt[@]}" sget Master 2>/dev/null | grep -oE '[0-9]+%' | head -n1 | tr -d '%')"
    if [ -z "$current" ]; then
        log "WARNING: impossible de lire le volume Master actuel (verifier MASTER_VOLUME_CARD / que le controle 'Master' existe -- voir 'amixer controls'), on part de 0."
        current=0
    fi

    if (( target <= current )); then
        set_master_volume "$target"
        log "Volume Master : $target% (deja au niveau cible ou au-dessus, pas de rampe necessaire)."
        return 0
    fi

    log "Volume Master : rampe progressive de ${current}% a ${target}% (${steps} paliers, anti-pop)..."
    for (( i = 1; i <= steps; i++ )); do
        step_pct=$(( current + (target - current) * i / steps ))
        set_master_volume "$step_pct"
        sleep "$step_delay"
    done
    set_master_volume "$target"  # garantit la valeur exacte en fin de rampe (arrondis des paliers)
    log "Volume Master : $target% atteint."
}

# ---------------------------------------------------------------------------
# pw-link helpers (replace qpwgraph for establishing connections)
# ---------------------------------------------------------------------------

# True if an OUTPUT port whose name contains $1 currently exists.
pw_output_port_exists() {
    pw-link -o 2>/dev/null | grep -qF -- "$1"
}

# True if an INPUT port whose name contains $1 currently exists.
pw_input_port_exists() {
    pw-link -i 2>/dev/null | grep -qF -- "$1"
}

# Prints the first OUTPUT port matching $1, or fails if none match.
# Logs a warning if the pattern is ambiguous (matches more than one port).
pw_resolve_output_port() {
    local pattern="$1" matches count
    matches="$(pw-link -o 2>/dev/null | grep -F -- "$pattern")"
    [ -z "$matches" ] && return 1
    count="$(printf '%s\n' "$matches" | grep -c .)"
    if [ "$count" -gt 1 ]; then
        log "WARNING: output port pattern '$pattern' matches $count ports, using the first one:"
        printf '%s\n' "$matches" | while read -r l; do log "  - $l"; done
    fi
    printf '%s\n' "$matches" | head -n1
}

# Prints the first INPUT port matching $1, or fails if none match.
# Logs a warning if the pattern is ambiguous (matches more than one port).
pw_resolve_input_port() {
    local pattern="$1" matches count
    matches="$(pw-link -i 2>/dev/null | grep -F -- "$pattern")"
    [ -z "$matches" ] && return 1
    count="$(printf '%s\n' "$matches" | grep -c .)"
    if [ "$count" -gt 1 ]; then
        log "WARNING: input port pattern '$pattern' matches $count ports, using the first one:"
        printf '%s\n' "$matches" | while read -r l; do log "  - $l"; done
    fi
    printf '%s\n' "$matches" | head -n1
}

# Creates a pw-link connection between two exact port names. Idempotent:
# treats an already-existing link as success rather than an error.
pw_connect() {
    local out="$1" in="$2" label="$3" output
    if output="$(pw-link "$out" "$in" 2>&1)"; then
        log "pw-link: $label : OK ($out -> $in)"
        return 0
    fi
    if printf '%s' "$output" | grep -qi -E "already|file exists"; then
        log "pw-link: $label : already connected ($out -> $in)"
        return 0
    fi
    log "ERROR: pw-link failed for $label ($out -> $in): $output"
    return 1
}
