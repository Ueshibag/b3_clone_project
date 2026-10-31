#!/bin/bash
# runb3.sh
#
# Startup script for the Hammond B3 organ clone (invoked via rc.local)
#
# Sequence:
# - waits for the Arduino devices to become available,
# - starts ttymidi (serial-to-ALSA MIDI bridge for the motherboard;
#   the PMK25H pedalboard enumerates natively as an ALSA MIDI device
#   through its Arduino Leonardo, so it does not require ttymidi),
# - starts setBfree (the organ emulator),
# - starts qpwgraph (the audio/MIDI patchbay, which remains running),
# - starts the Python B3 clone dashboard, then sends the synchronization byte
#   to the motherboard so it can initialize the drawbars and controls
#   and start its internal tasks.
#
# This script has to be copied to /usr/local/bin on the Raspberry PI.
#
set -u

export HOME="/home/pi"
export DISPLAY=:0

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$SCRIPT_DIR/b3_lib.sh"

# Rotation des logs : on garde les LOG_KEEP derniers demarrages (fichier.1 =
# le precedent, fichier.2 = celui d'avant...) au lieu d'ecraser le log a
# chaque lancement. Le log courant repart vide a chaque demarrage.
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
rotate_log "$B3_LOG_FILE"

# ---------------------------------------------------------------------------
# Configuration
# ---------------------------------------------------------------------------
B3_HOME="/home/pi/b3_clone"

MB_DEV="/dev/b3_motherboard"
PEDALS_DEV="/dev/b3_pedals"

TTYMIDI_BIN="/usr/local/bin/ttymidi"
ALSA_PORT_NAME="b3_alsa_midi_motherboard"

SETBFREE_BIN="/opt/setBfree/bin/setBfree"

# --- Arrangeur automatique (rpi_upper/midi_arranger/engine) -----------------
# Déployé via rpi_upper/scripts/deploy_engine.sh -- adapter ces chemins si tu
# changes l'emplacement de déploiement.
ARRANGER_BIN="/home/pi/midi_arranger/engine/build/rpi5-release/app/arranger_engine"
ARRANGER_STYLE_DIR="/home/pi/midi_arranger/styles/Chicago12bar"
ARRANGER_LOWER_CHANNEL=1
ARRANGER_UPPER_CHANNEL=0
ARRANGER_OSC_PORT=9000
# Notes MIDI GM percussion des clics du métronome -- vide = valeurs par
# défaut du moteur (Cowbell/Side Stick, voir Metronome::kAccentNote/
# kRegularNote). À ajuster ICI (sans recompiler) si le volume perçu reste
# insuffisant avec la soundfont chargée : voir table General MIDI percussion
# (ex. 49 = Crash Cymbal 1, 42 = Closed Hi-Hat, tres audibles egalement).
ARRANGER_METRONOME_ACCENT_NOTE=""
ARRANGER_METRONOME_REGULAR_NOTE=""
# IP ethernet du RPi lower (lien direct dédié, pas le WiFi) -- voir
# rpi_lower/config/. À METTRE À JOUR si cette IP change.
ARRANGER_STATUS_HOST="192.168.10.107"
ARRANGER_STATUS_PORT=9001
ARRANGER_LOG_FILE="$B3_LOG_DIR/arranger_engine.log"

# --- FluidSynth : synthétiseur de l'arrangeur (basse/batterie/piano/guitare/
# cordes -- PAS setBfree, qui n'émule qu'un orgue Hammond et ne sait pas
# rendre ces instruments) ---------------------------------------------------
# Gain global (-g fluidsynth) : le défaut FluidSynth est 0.2, délibérément
# bas pour éviter tout écrêtage avec beaucoup de voix simultanées -- sans
# rapport avec le niveau de setBfree (moteur de synthèse totalement
# différent, propre étage de gain interne). Si TOUTE la sortie FluidSynth
# (métronome ET instruments de l'arrangeur) semble faible par rapport à
# l'orgue, c'est ce réglage qu'il faut remonter en premier, PAS le volume
# ALSA "Master" (qui agit après le mixage, uniformément sur tout -- monter
# Master pour compenser un FluidSynth trop bas monte aussi l'orgue déjà bien
# réglé). Valeurs valides : 0 < gain < 10 (voir `fluidsynth --help`).
# Augmenter PROGRESSIVEMENT (ex. 1.0, puis 2.0...) et vérifier l'absence
# d'écrêtage/saturation à pleine polyphonie (accord tenu + plusieurs
# instruments simultanés) avant de valider une valeur définitive.
FLUIDSYNTH_GAIN="1.5"
FLUIDSYNTH_BIN="/usr/bin/fluidsynth"
SOUNDFONT_PATH="/home/pi/soundfonts/ColomboGMGS2.sf2"
FLUIDSYNTH_MIDI_CLIENT_NAME="fluidsynth_arranger"  # passe a fluidsynth mais n'affecte pas le nom du port pw-link (voir FLUIDSYNTH_MIDI_IN_PATTERN plus bas)
FLUIDSYNTH_LOG_FILE="$B3_LOG_DIR/fluidsynth.log"
rotate_log "$FLUIDSYNTH_LOG_FILE"
rotate_log "$ARRANGER_LOG_FILE"

# --- pw-link port patterns (replace qpwgraph) -------------------------------
# These are matched with `grep -F` against the output of `pw-link -o`/`-i`,
# so they only need to be a unique, literal substring of the real port name.
# VERIFY THESE on your Pi before relying on them: run
#   pw-link -o     # lists every available OUTPUT port
#   pw-link -i     # lists every available INPUT port
# and adjust the patterns below to match what you actually see.

# setBfree JACK ports, as bridged into PipeWire via pw-jack.
SETBFREE_MIDI_IN_PATTERN="setBfree:midi_in"
# Port MIDI virtuel cree par b3_up_controller.py (mido.open_output(...,
# virtual=True)) pour les commandes Volume/Reverb/Overdrive envoyees
# depuis le GUI upper (boutons rotatifs tactiles, ex-encodeurs physiques --
# voir decisions.md). N'existe qu'UNE FOIS le GUI Python demarre, donc
# resolu/connecte plus bas dans ce script, apres son lancement -- pas ici
# avec les autres patterns, qui sont tous deja disponibles a ce stade.
B3_VIRTUAL_MIDI_OUT_PATTERN="B3_Virtual_MIDI_Port"
SETBFREE_AUDIO_OUT_L_PATTERN="setBfree:out_left"
SETBFREE_AUDIO_OUT_R_PATTERN="setBfree:out_right"

# Motherboard ALSA MIDI output, created by ttymidi under the name given by
# ALSA_PORT_NAME above -- this one should be reliable since we control the name.
MB_MIDI_OUT_PATTERN="$ALSA_PORT_NAME"

# Pedalboard ALSA MIDI output (Arduino Leonardo, enumerates natively).
# CHANGE "PMK25H" below to whatever `pw-link -o` actually shows for it.
PEDALS_MIDI_OUT_PATTERN="Arduino Leonardo"

# arranger_engine ALSA ports -- noms fixes cote ALSA (voir
# AlsaSequencerPort::AlsaSequencerPort, client "arranger_engine" avec ports
# "arranger_in"/"arranger_out"). Le pont "Midi-Bridge:" de ce Pi accole
# client+port SANS separateur (confirme : "arranger_enginearranger_in", pas
# "arranger_engine:arranger_in") -- on ne retient donc que le suffixe de port,
# distinctif a lui seul, plutot que de deviner la convention de prefixe.
ARRANGER_MIDI_IN_PATTERN="arranger_in"
ARRANGER_MIDI_OUT_PATTERN="arranger_out"

# FluidSynth : entree MIDI. Le nom reel observe est
# "Midi-Bridge:FLUID Synth (<PID>)Synth input port (<PID>:0) (playback)" --
# -o midi.alsa_seq.id=... n'affecte PAS ce nom (verifie sur fluidsynth 2.4.4,
# malgre la documentation officielle du parametre). "FLUID Synth" est stable
# d'un lancement a l'autre (le PID, lui, change a chaque fois).
FLUIDSYNTH_MIDI_IN_PATTERN="FLUID Synth"

# FluidSynth : sortie audio -- noms confirmes sur ce Pi (client JACK natif via
# pw-jack, comme setBfree) : "fluidsynth:left" / "fluidsynth:right".
FLUIDSYNTH_AUDIO_OUT_L_PATTERN="fluidsynth:left"
FLUIDSYNTH_AUDIO_OUT_R_PATTERN="fluidsynth:right"

# System audio playback (ALSA sink), left/right channels.
# CHANGE these to whatever `pw-link -i` actually shows on your Pi, e.g.
# something like "alsa_output.platform-fe...analog-stereo:playback_FL".
SYSTEM_PLAYBACK_L_PATTERN="platform-soc_107c000000_sound.stereo-fallback:playback_FL"
SYSTEM_PLAYBACK_R_PATTERN="platform-soc_107c000000_sound.stereo-fallback:playback_FR"

DASHBOARD_PYTHON="$B3_HOME/.venv/bin/python"
DASHBOARD_SCRIPT="$B3_HOME/b3_up_gui.py"

# --- Volume ALSA ("Master") --------------------------------------------------
# Voir set_master_volume/ramp_master_volume dans b3_lib.sh. MASTER_VOLUME_CARD
# reste vide par defaut (carte ALSA par defaut) -- a renseigner seulement si
# plusieurs cartes son sont presentes sur ce Pi et que "Master" est ambigu
# (verifier avec `aplay -l` puis `amixer -c <N> controls`).
MASTER_VOLUME_CARD=""
MASTER_VOLUME_FLOOR=0
MASTER_VOLUME_TARGET=95

SYNC_BYTE='X'

# Must match HANDSHAKE_ACK_CHANNEL/CONTROLLER/VALUE in b3_common.h on the
# Arduino side exactly -- if you change one side, change the other.
HANDSHAKE_ACK_CHANNEL=15
HANDSHAKE_ACK_CONTROLLER=102
HANDSHAKE_ACK_VALUE=127
HANDSHAKE_TIMEOUT_S=5

log "=== runb3: startup ==="

# Volume au plancher AVANT de lancer quoi que ce soit qui produit du son
# (ttymidi, setBfree, l'arrangeur, FluidSynth) -- toute l'initialisation de
# la chaine audio se fait ainsi dans le silence ou presque. La remontee
# progressive au volume cible n'intervient qu'en tout dernier, une fois la
# chaine complete confirmee etablie (voir fin de script) -- voir le
# commentaire de section dans b3_lib.sh pour le raisonnement complet.
set_master_volume "$MASTER_VOLUME_FLOOR"
log "Volume Master : plancher a ${MASTER_VOLUME_FLOOR}% (securite anti-pop, remontee en fin de script)."

if [[ "$FLUIDSYNTH_AUDIO_OUT_L_PATTERN" == CHANGEME_* || "$FLUIDSYNTH_AUDIO_OUT_R_PATTERN" == CHANGEME_* ]]; then
    log "ERROR: FLUIDSYNTH_AUDIO_OUT_L_PATTERN/R_PATTERN n'ont pas ete verifies sur ce Pi."
    log "  Lance FluidSynth une fois a la main (memes options que ci-dessous), puis"
    log "  'pw-link -o' pour trouver le vrai nom, et mets a jour ces deux variables."
    exit 1
fi

# ---------------------------------------------------------------------------
# Wait for Arduino boards presence
# ---------------------------------------------------------------------------
wait_for_condition "the $MB_DEV peripheral" 50 0.2 device_exists "$MB_DEV" || exit 1
log "$MB_DEV : OK"

wait_for_condition "the $PEDALS_DEV peripheral" 50 0.2 device_exists "$PEDALS_DEV" || exit 1
log "$PEDALS_DEV : OK"

# Permissions on /dev/b3_* are expected from an udev rule (GROUP="dialout", MODE="0660").
# We check and log a warning if the rule does not exist, or if the current user is not
# a member of the dialout group.
for dev in "$MB_DEV" "$PEDALS_DEV"; do
    if [ ! -r "$dev" ] || [ ! -w "$dev" ]; then
        log "WARNING: missing permissions on $dev -- check the udev rule (GROUP=dialout, MODE=0660) and that the current user belongs to the dialout group."
    fi
done

# ---------------------------------------------------------------------------
# ttymidi : serial link bridge <-> Arduino Due mother board MIDI ALSA port
# ---------------------------------------------------------------------------
"$TTYMIDI_BIN" -s "$MB_DEV" -n "$ALSA_PORT_NAME" -v &
TTYMIDI_PID=$!

if ! wait_for_condition "the ALSA $ALSA_PORT_NAME port (ttymidi)" 50 0.2 alsa_port_exists "$ALSA_PORT_NAME"; then
    if process_alive "$TTYMIDI_PID"; then
        log "ERROR: ttymidi (PID $TTYMIDI_PID) is running but did not create the expected ALSA port."
    else
        log "ERROR: ttymidi stopped prematurely."
    fi
    exit 1
fi
log "ttymidi : OK ($ALSA_PORT_NAME ALSA port)"

# ---------------------------------------------------------------------------
# setBfree : the organ emulator
# ---------------------------------------------------------------------------
/usr/bin/pw-jack "$SETBFREE_BIN" &
SETBFREE_PID=$!

wait_for_condition "pw-jack setBfree (PID $SETBFREE_PID)" 25 0.2 process_alive "$SETBFREE_PID" || exit 1
log "pw-jack setBfree : OK (PID $SETBFREE_PID)"

# ---------------------------------------------------------------------------
# arranger_engine : arrangeur automatique (accompagnement rythmique)
# ---------------------------------------------------------------------------
ARRANGER_EXTRA_ARGS=()
[ -n "$ARRANGER_METRONOME_ACCENT_NOTE" ] && ARRANGER_EXTRA_ARGS+=(--metronome-accent-note "$ARRANGER_METRONOME_ACCENT_NOTE")
[ -n "$ARRANGER_METRONOME_REGULAR_NOTE" ] && ARRANGER_EXTRA_ARGS+=(--metronome-regular-note "$ARRANGER_METRONOME_REGULAR_NOTE")

"$ARRANGER_BIN" --style "$ARRANGER_STYLE_DIR" \
    --lower-channel "$ARRANGER_LOWER_CHANNEL" --upper-channel "$ARRANGER_UPPER_CHANNEL" \
    --osc-port "$ARRANGER_OSC_PORT" \
    --status-host "$ARRANGER_STATUS_HOST" --status-port "$ARRANGER_STATUS_PORT" \
    "${ARRANGER_EXTRA_ARGS[@]}" \
    >> "$ARRANGER_LOG_FILE" 2>&1 &
ARRANGER_PID=$!

wait_for_condition "arranger_engine (PID $ARRANGER_PID)" 25 0.2 process_alive "$ARRANGER_PID" || {
    log "ERROR: arranger_engine did not start -- see $ARRANGER_LOG_FILE for details."
    exit 1
}
log "arranger_engine : OK (PID $ARRANGER_PID)"

# ---------------------------------------------------------------------------
# FluidSynth : synthétiseur GM pour les instruments d'accompagnement générés
# par l'arrangeur (basse/batterie/piano/guitare/cordes)
# ---------------------------------------------------------------------------
# -o synth.midi-bank-select=gs (mode par defaut de FluidSynth, mis ici de
# maniere explicite) : ColomboGMGS2 (voir SOUNDFONT_PATH) organise ses
# variations d'instruments UNIQUEMENT via Bank Select MSB, pas LSB --
# confirme en listant ses presets (`fluidsynth ... puis inst 1`, 52 banques
# distinctes, toutes indexees par MSB). Le mode xg essaye plus tot cette
# session (voir historique) supposait une soundfont organisee par LSB (le
# cas du vrai XG Yamaha), mais AUCUNE soundfont compatible FluidSynth
# trouvee ne l'est reellement -- FluidSynth ne combine jamais MSB+LSB (voir
# issue upstream #1524, fermee "wontfix"). Valide a l'oreille sur materiel :
# mode xg + ColomboGMGS2 sonnait nettement moins bien que gs + ColomboGMGS2.
/usr/bin/pw-jack "$FLUIDSYNTH_BIN" -a jack -m alsa_seq -o midi.alsa_seq.id="$FLUIDSYNTH_MIDI_CLIENT_NAME" \
    -o synth.midi-bank-select=gs \
    -g "$FLUIDSYNTH_GAIN" \
    -is "$SOUNDFONT_PATH" >> "$FLUIDSYNTH_LOG_FILE" 2>&1 &
FLUIDSYNTH_PID=$!

wait_for_condition "FluidSynth (PID $FLUIDSYNTH_PID)" 25 0.2 process_alive "$FLUIDSYNTH_PID" || {
    log "ERROR: FluidSynth did not start -- see $FLUIDSYNTH_LOG_FILE for details."
    exit 1
}
log "FluidSynth : OK (PID $FLUIDSYNTH_PID)"

# ---------------------------------------------------------------------------
# PipeWire connections : Arduino <-> setBfree <-> system audio (pw-link)
# ---------------------------------------------------------------------------
wait_for_condition "the setBfree MIDI input port" 50 0.2 \
    pw_input_port_exists "$SETBFREE_MIDI_IN_PATTERN" || {
    log "ERROR: setBfree MIDI input port not found (pattern: $SETBFREE_MIDI_IN_PATTERN)."
    exit 1
}
SETBFREE_MIDI_IN="$(pw_resolve_input_port "$SETBFREE_MIDI_IN_PATTERN")"

wait_for_condition "the setBfree audio output (L)" 50 0.2 \
    pw_output_port_exists "$SETBFREE_AUDIO_OUT_L_PATTERN" || {
    log "ERROR: setBfree audio output (L) not found (pattern: $SETBFREE_AUDIO_OUT_L_PATTERN)."
    exit 1
}
SETBFREE_OUT_L="$(pw_resolve_output_port "$SETBFREE_AUDIO_OUT_L_PATTERN")"

wait_for_condition "the setBfree audio output (R)" 50 0.2 \
    pw_output_port_exists "$SETBFREE_AUDIO_OUT_R_PATTERN" || {
    log "ERROR: setBfree audio output (R) not found (pattern: $SETBFREE_AUDIO_OUT_R_PATTERN)."
    exit 1
}
SETBFREE_OUT_R="$(pw_resolve_output_port "$SETBFREE_AUDIO_OUT_R_PATTERN")"

wait_for_condition "the motherboard ALSA MIDI output port" 150 0.2 \
    pw_output_port_exists "$MB_MIDI_OUT_PATTERN" || {
    log "ERROR: motherboard MIDI port not found (pattern: $MB_MIDI_OUT_PATTERN)."
    exit 1
}
MB_MIDI_OUT="$(pw_resolve_output_port "$MB_MIDI_OUT_PATTERN")"

wait_for_condition "the pedalboard ALSA MIDI output port" 50 0.2 \
    pw_output_port_exists "$PEDALS_MIDI_OUT_PATTERN" || {
    log "ERROR: pedalboard MIDI port not found (pattern: $PEDALS_MIDI_OUT_PATTERN)."
    exit 1
}
PEDALS_MIDI_OUT="$(pw_resolve_output_port "$PEDALS_MIDI_OUT_PATTERN")"

wait_for_condition "the arranger_engine MIDI input port" 50 0.2 \
    pw_input_port_exists "$ARRANGER_MIDI_IN_PATTERN" || {
    log "ERROR: arranger_engine MIDI input port not found (pattern: $ARRANGER_MIDI_IN_PATTERN)."
    exit 1
}
ARRANGER_MIDI_IN="$(pw_resolve_input_port "$ARRANGER_MIDI_IN_PATTERN")"

wait_for_condition "the arranger_engine MIDI output port" 50 0.2 \
    pw_output_port_exists "$ARRANGER_MIDI_OUT_PATTERN" || {
    log "ERROR: arranger_engine MIDI output port not found (pattern: $ARRANGER_MIDI_OUT_PATTERN)."
    exit 1
}
ARRANGER_MIDI_OUT="$(pw_resolve_output_port "$ARRANGER_MIDI_OUT_PATTERN")"

wait_for_condition "the FluidSynth MIDI input port" 50 0.2 \
    pw_input_port_exists "$FLUIDSYNTH_MIDI_IN_PATTERN" || {
    log "ERROR: FluidSynth MIDI input port not found (pattern: $FLUIDSYNTH_MIDI_IN_PATTERN)."
    exit 1
}
FLUIDSYNTH_MIDI_IN="$(pw_resolve_input_port "$FLUIDSYNTH_MIDI_IN_PATTERN")"

wait_for_condition "the FluidSynth audio output (L)" 50 0.2 \
    pw_output_port_exists "$FLUIDSYNTH_AUDIO_OUT_L_PATTERN" || {
    log "ERROR: FluidSynth audio output (L) not found (pattern: $FLUIDSYNTH_AUDIO_OUT_L_PATTERN)."
    exit 1
}
FLUIDSYNTH_OUT_L="$(pw_resolve_output_port "$FLUIDSYNTH_AUDIO_OUT_L_PATTERN")"

wait_for_condition "the FluidSynth audio output (R)" 50 0.2 \
    pw_output_port_exists "$FLUIDSYNTH_AUDIO_OUT_R_PATTERN" || {
    log "ERROR: FluidSynth audio output (R) not found (pattern: $FLUIDSYNTH_AUDIO_OUT_R_PATTERN)."
    exit 1
}
FLUIDSYNTH_OUT_R="$(pw_resolve_output_port "$FLUIDSYNTH_AUDIO_OUT_R_PATTERN")"

wait_for_condition "the system playback port (L)" 50 0.2 \
    pw_input_port_exists "$SYSTEM_PLAYBACK_L_PATTERN" || {
    log "ERROR: system playback port (L) not found (pattern: $SYSTEM_PLAYBACK_L_PATTERN)."
    exit 1
}
SYSTEM_PLAYBACK_L="$(pw_resolve_input_port "$SYSTEM_PLAYBACK_L_PATTERN")"

wait_for_condition "the system playback port (R)" 50 0.2 \
    pw_input_port_exists "$SYSTEM_PLAYBACK_R_PATTERN" || {
    log "ERROR: system playback port (R) not found (pattern: $SYSTEM_PLAYBACK_R_PATTERN)."
    exit 1
}
SYSTEM_PLAYBACK_R="$(pw_resolve_input_port "$SYSTEM_PLAYBACK_R_PATTERN")"

pw_connect "$MB_MIDI_OUT" "$SETBFREE_MIDI_IN" "motherboard -> setBfree MIDI" || exit 1
pw_connect "$PEDALS_MIDI_OUT" "$SETBFREE_MIDI_IN" "pedalboard -> setBfree MIDI" || exit 1
pw_connect "$SETBFREE_OUT_L" "$SYSTEM_PLAYBACK_L" "setBfree -> system audio (L)" || exit 1
pw_connect "$SETBFREE_OUT_R" "$SYSTEM_PLAYBACK_R" "setBfree -> system audio (R)" || exit 1

# Le pedalier ne participe pas a la detection d'accords (decision actee,
# voir docs/midi_arranger/) -- seule la carte mere (claviers manuels)
# alimente l'arrangeur. MB_MIDI_OUT a donc deux abonnes simultanes
# (setBfree ET l'arrangeur), ce qu'ALSA/PipeWire gerent nativement.
pw_connect "$MB_MIDI_OUT" "$ARRANGER_MIDI_IN" "motherboard -> arranger MIDI" || exit 1

# La sortie MIDI de l'arrangeur va vers FluidSynth -- PAS vers setBfree, qui
# n'emule qu'un orgue Hammond et ne sait pas rendre basse/batterie/piano/
# guitare/cordes. FluidSynth synthetise, puis SA sortie audio rejoint le
# systeme audio exactement comme celle de setBfree (les deux se melangent
# nativement au niveau du sink de lecture).
pw_connect "$ARRANGER_MIDI_OUT" "$FLUIDSYNTH_MIDI_IN" "arranger -> FluidSynth MIDI" || exit 1
pw_connect "$FLUIDSYNTH_OUT_L" "$SYSTEM_PLAYBACK_L" "FluidSynth -> system audio (L)" || exit 1
pw_connect "$FLUIDSYNTH_OUT_R" "$SYSTEM_PLAYBACK_R" "FluidSynth -> system audio (R)" || exit 1

log "pw-link connections : OK"

# ---------------------------------------------------------------------------
# Raspberry PI Python dashboard (needs the X server -- customtkinter GUI)
# ---------------------------------------------------------------------------
if [ -n "${DISPLAY:-}" ]; then
    wait_for_condition "($DISPLAY) X server" 150 0.2 xserver_ready || \
        log "WARNING: the X server did not reply within 30s, we try to launch the dashboard anyway."
fi

"$DASHBOARD_PYTHON" "$DASHBOARD_SCRIPT" &
DASHBOARD_PID=$!

wait_for_condition "Python dashboard (PID $DASHBOARD_PID)" 25 0.2 process_alive "$DASHBOARD_PID" || exit 1
log "Python dashboard : OK (PID $DASHBOARD_PID)"

# Connexion du port MIDI virtuel du GUI upper (Volume/Reverb/Overdrive,
# boutons rotatifs tactiles) vers setBfree -- bug reel trouve sur
# materiel : ce port n'a JAMAIS ete connecte automatiquement (absent de ce
# script jusqu'ici), donc aucune commande envoyee depuis ces boutons
# n'atteignait setBfree, quel que soit leur reglage. Ne peut se faire
# qu'ICI, apres le demarrage confirme du dashboard : le port n'existe pas
# avant que b3_up_controller.py n'ouvre son port MIDI virtuel (voir
# B3_VIRTUAL_MIDI_OUT_PATTERN plus haut).
wait_for_condition "the B3 virtual MIDI output port (GUI upper)" 50 0.2 \
    pw_output_port_exists "$B3_VIRTUAL_MIDI_OUT_PATTERN" || {
    log "ERROR: B3 virtual MIDI port not found (pattern: $B3_VIRTUAL_MIDI_OUT_PATTERN)."
    exit 1
}
B3_VIRTUAL_MIDI_OUT="$(pw_resolve_output_port "$B3_VIRTUAL_MIDI_OUT_PATTERN")"
pw_connect "$B3_VIRTUAL_MIDI_OUT" "$SETBFREE_MIDI_IN" "GUI upper (Volume/Reverb/Overdrive) -> setBfree MIDI" || exit 1

# ---------------------------------------------------------------------------
# Initialisation of drawbars and controls : the sync byte expected by the
# Arduino firmware is sent.
# ---------------------------------------------------------------------------

# Wait for the firmware's handshake acknowledgment (a Control Change MIDI
# message, see send_handshake_ack() in b3_common.h/.cpp) : this confirms
# the drawbars/controls initial-state dump has actually been transmitted,
if ! wait_for_handshake_ack "$ALSA_PORT_NAME" "$HANDSHAKE_ACK_CHANNEL" "$HANDSHAKE_ACK_CONTROLLER" "$HANDSHAKE_ACK_VALUE" "$HANDSHAKE_TIMEOUT_S" "$MB_DEV" "$SYNC_BYTE"; then
    log "ERROR: no acknowledgement received from Arduino firmware after ${HANDSHAKE_TIMEOUT_S}s -- check the firmware did receive the sync byte and that HANDSHAKE_ACK_* matches between runb3 and b3_common.h."
    exit 1
fi

log "Drawbars and controls initialized (acknowledgement received from firmware)."

# Chaine audio et handshake confirmes : on peut remonter le volume en toute
# securite, PROGRESSIVEMENT (anti-pop) -- voir set_master_volume au tout
# debut du script et ramp_master_volume dans b3_lib.sh.
ramp_master_volume "$MASTER_VOLUME_TARGET"

log "=== runb3: completed successfully ==="
exit 0
