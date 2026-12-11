"""
b3_up_controller.py

Controller for the Hammond B3 clone organ dashboard.  Handles all logic triggered by user
actions on the GUI as well as incoming MIDI messages from the Arduino DUE
(drawbars + control panel) and incoming UDP commands from the lower Raspberry Pi
(RPI-LO).
"""

import atexit
import logging
import math
import os
import platform
import socket
import subprocess
import threading
import time
from time import sleep
from typing import Optional
import alsaaudio
import mido


logger = logging.getLogger("b3clone")

# ---------------------------------------------------------------------------
# Serial device (set up by udev rules + runb3)
# ---------------------------------------------------------------------------
MOTHERBOARD_SERIAL_DEVICE = "/dev/b3_motherboard"

# ---------------------------------------------------------------------------
# ALSA MIDI port name created by ttymidi in runb3.
# With the unified Arduino DUE architecture there is now a single port.
# ---------------------------------------------------------------------------
ALSA_MIDI_PORT_NAME = "b3_alsa_midi_motherboard"

# ---------------------------------------------------------------------------
# MIDI controllers
# ---------------------------------------------------------------------------
REVERB_MIDI_CONTROL    = 91
OVERDRIVE_MIDI_CONTROL = 93


# ---------------------------------------------------------------------------
# ALSA mixer (IQaudIO DAC+, card index 2 per `aplay -l`)
# ---------------------------------------------------------------------------
IQ_AUDIO_CARD_INDEX = 2

# ---------------------------------------------------------------------------
# Value ranges
# ---------------------------------------------------------------------------
VOLUME_MIN    = 50
VOLUME_MAX    = 100
VOLUME_STEP   = 1

REVERB_MIN    = 0    # plancher a 2 retire a la demande utilisateur (test :
                      # le residu audible au minimum, avec REVERB_MIN=2,
                      # etait plus genant que les craquements que ce
                      # plancher etait cense eviter -- a resurveiller si des
                      # craquements apparaissent effectivement a value=0).
REVERB_MAX    = 127
REVERB_STEP   = 1

OVERDRIVE_MIN  = 0
OVERDRIVE_MAX  = 127
OVERDRIVE_STEP = 1

# ---------------------------------------------------------------------------
# Percussion MIDI program numbers (from setBfree default.pgm)
# ---------------------------------------------------------------------------
# Percussion enable MIDI CC Controller
PERC_ENABLE_CTRL = 80

PERCUSSION_OFF = 32
PERCUSSION_ON = 33

# Vibrato-Chorus knob MIDI CC Controller
VIBRATO_CHORUS_CTRL = 92

# Vibrato-Chorus CC values; delta between each value is 22.
# Must be consistent with values chosen in the b3_controls.h firmware file.
V1 = 10
C1 = 32
V2 = 54
C2 = 76
V3 = 98
C3 = 120
VIBRATO_CHORUS_VALUES = [V1, C1, V2, C2, V3, C3]
VIBRATO_CHORUS_NAMES = {
    V1: "V-1",
    C1: "C-1",
    V2: "V-2",
    C2: "C-2",
    V3: "V-3",
    C3: "C-3",
}

# ---------------------------------------------------------------------------
# Drawbars MIDI controllers and position mapping
# ---------------------------------------------------------------------------
DRAWBAR16 = 70   # lowest MIDI controller index for drawbars
DRAWBAR1  = 78   # highest

#               pos:  0    1   2   3   4   5   6   7   8
DRAWBAR_POSITIONS = [127, 110, 92, 79, 63, 47, 31, 15, 0]

# Pre-build a reverse lookup {midi_value: drawbar_position} for O(1) access
# and to surface any duplicates at import time rather than at runtime.
_DRAWBAR_VALUE_TO_POS: dict[int, int] = {
    v: i for i, v in enumerate(DRAWBAR_POSITIONS)
}

# ---------------------------------------------------------------------------
# Middle C location on the manual (Hammond Organ Complete, "About Notation",
# p. 26). Keys are counted from the lowest C of the 61-key manual (C1).
#   16' above 3                  -> Middle C is on C4
#   16' inactive, 8' above 3     -> C3
#   no drawbar below 4' active   -> C2
# Anything not covered by those rows keeps the normal position, C3.
# ---------------------------------------------------------------------------
MIDDLE_C_PULLED_OUT_ABOVE = 3   # "above 3"
MIDDLE_C_ACTIVE_ABOVE = 0       # "active" = any position above 0


def get_middle_c_position(dbars: str) -> Optional[str]:
    """
    Returns the manual key that sounds Middle C ("C2", "C3" or "C4") for a
    9-character drawbar string (positions 0-8, ordered 16', 5 1/3', 8', 4'...),
    or None while positions are still unknown (e.g. "XXXXXXXXX" at startup).
    """
    try:
        p16, p513, p8 = int(dbars[0]), int(dbars[1]), int(dbars[2])
    except (ValueError, IndexError):
        return None

    if p16 > MIDDLE_C_PULLED_OUT_ABOVE:
        return "C4"
    if max(p16, p513, p8) <= MIDDLE_C_ACTIVE_ABOVE:
        return "C2"
    return "C3"


LOWER_DRAWBARS_SETTINGS: list[str] = [
    "858000000", "008670003", "568000008",
    "865000008", "808000008", "008600003",
]
UPPER_DRAWBARS_SETTINGS: list[str] = [
    "888000000", "888800007", "008500006",
    "008885004", "008880000", "800000008",
]

# ---------------------------------------------------------------------------
# Lower presets (1-6) and Upper presets (7-12)
# ---------------------------------------------------------------------------
LOWER_0 = 1
UPPER_5 = 12


# ---------------------------------------------------------------------------
# Upper keyboard, Lower keyboard and Pedals MIDI channels
# ---------------------------------------------------------------------------
UPPER_MIDI_CHNL = 0
LOWER_MIDI_CHNL = 1
BASS_MIDI_CHNL  = 2

# ---------------------------------------------------------------------------
# Arduino reset and shutdown commands
# ---------------------------------------------------------------------------
RESET_CMD = "R"
SHUTDOWN_CMD = "S"
SYNC_BYTE = "X"

# Extinction du Pi lower : message OSC /system/shutdown (UDP) vers le
# dashboard, qui n'obeit qu'a l'adresse IP de ce Pi upper.
LOWER_PI_HOST = "192.168.10.107"
LOWER_PI_OSC_PORT = 9001
LOWER_PI_SHUTDOWN_ADDRESS = "/system/shutdown"
LOWER_PI_SHUTDOWN_TOKEN = "b3-shutdown"
LOWER_PI_SHUTDOWN_SENDS = 2          # UDP sans accuse : on envoie 2 fois
LOWER_PI_SHUTDOWN_GAP_S = 0.2

# ---------------------------------------------------------------------------
# The Arduino's handshaking acknowledge is a MIDI message
# ---------------------------------------------------------------------------
HANDSHAKE_ACK_CHANNEL = 15
HANDSHAKE_ACK_CONTROLLER = 102
HANDSHAKE_ACK_VALUE = 127
HANDSHAKE_TIMEOUT_S = 5.0

# Set by handle_control_change() as soon as the Arduino's handshake-ack CC
# is seen; wait_for_arduino_handshake_ack() just waits on it. Using an Event
# rather than polling the MIDI port directly, since that port already has a
# permanent callback (self.midi_in_controls.callback = self.on_midi_message)
# and mido/rtmidi delivers messages to either the callback OR a poll/receive
# call, not both -- an Event lets the normal callback-based dispatch keep
# handling every other CC message untouched while this one code path also
# gets notified.
_arduino_handshake_ack_event = threading.Event()

# ---------------------------------------------------------------------------
# Module-level helpers
# ---------------------------------------------------------------------------

def get_progress_from_volume(v: int) -> float:
    """
    Maps a [VOLUME_MIN, VOLUME_MAX] integer to a [0.0, 1.0] progress-bar
    float using a quadratic curve so that the visual feedback feels more
    natural (volume is perceived logarithmically by the human ear).

    :param v: current volume value
    :return:  clamped progress bar value in [0.0, 1.0]
    """
    p = 0.00016 * math.pow(v, 2) - 0.006 * v
    return max(0.0, min(1.0, p))


def get_volume_from_progress(p: float) -> int:
    """
    Inverse of ``get_progress_from_volume`` -- positive root of the same
    quadratic curve, used by the interactive Volume knob (drag gesture on
    the GUI, see knobs.RotaryKnob) to convert a [0.0, 1.0] progress back to
    a [VOLUME_MIN, VOLUME_MAX] integer. Round-trips exactly (verified
    across the whole VOLUME_MIN..VOLUME_MAX range) with
    ``get_progress_from_volume``.

    :param p: progress in [0.0, 1.0]
    :return:  volume value, clamped to [VOLUME_MIN, VOLUME_MAX]
    """
    a, b, c = 0.00016, -0.006, -p
    v = (-b + math.sqrt(b * b - 4 * a * c)) / (2 * a)
    return max(VOLUME_MIN, min(VOLUME_MAX, round(v)))


def _osc_pad(data: bytes) -> bytes:
    """Termine par un NUL puis complete a un multiple de 4 octets (OSC 1.0)."""
    return data + b"\x00" * (4 - len(data) % 4)


def send_lower_pi_shutdown() -> None:
    """Demande au Pi lower de s'eteindre (OSC /system/shutdown, 1 argument
    chaine = jeton). Paquet OSC encode a la main : pas de dependance
    python-osc sur ce Pi. Ne leve jamais : un Pi lower absent ne doit pas
    empecher l'extinction du Pi upper."""
    packet = (_osc_pad(LOWER_PI_SHUTDOWN_ADDRESS.encode())
              + _osc_pad(b",s")
              + _osc_pad(LOWER_PI_SHUTDOWN_TOKEN.encode()))
    try:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
            for i in range(LOWER_PI_SHUTDOWN_SENDS):
                if i:
                    time.sleep(LOWER_PI_SHUTDOWN_GAP_S)
                sock.sendto(packet, (LOWER_PI_HOST, LOWER_PI_OSC_PORT))
        logger.info("Ordre d'arret envoye au Pi lower", extra={"class_name": "B3Controller"})
    except OSError as exc:
        logger.error("Envoi de l'ordre d'arret au Pi lower impossible : %s", exc,
                     extra={"class_name": "B3Controller"})


def send_arduino_cmd(cmd: str) -> None:
    """
    Sends a newline-terminated command string to the Arduino DUE over the
    serial device.
    Uses ``printf`` instead of ``echo`` to avoid shell-specific echo flag
    differences across platforms, and passes the command as a quoted positional
    argument so no user-supplied content is ever interpreted as a shell pattern.

    :param cmd: command string (e.g. ``"UA"``, ``"S"``)
    """
    logger.info("send_arduino_cmd: %s", cmd)
    try:
        subprocess.run(
            ["bash", "-c", f"printf '%s\\n' {cmd!r} > {MOTHERBOARD_SERIAL_DEVICE}"],
            check=True,
        )
    except subprocess.CalledProcessError as exc:
        logger.error("Failed to write command %r to Arduino: %s", cmd, exc)


def send_arduino_sync_byte() -> None:
    """
    Sends the single raw sync byte ('X', no trailing newline) that
    runb3.sh sends at startup (see wait_for_handshake_ack() in b3_lib.sh)
    to make the Arduino DUE dump its drawbars/controls initial state and
    start its internal tasks. Meant to be called right after a reset
    command has been sent to the Arduino, since a reset re-runs the
    firmware's setup() and it will be waiting for this same byte again,
    exactly as on a fresh boot.
    """
    logger.info("send_arduino_sync_byte: sending sync byte %r", SYNC_BYTE)
    try:
        subprocess.run(
            ["bash", "-c", f"printf '%s' {SYNC_BYTE!r} > {MOTHERBOARD_SERIAL_DEVICE}"],
            check=True,
        )
    except subprocess.CalledProcessError as exc:
        logger.error("Failed to send sync byte to Arduino: %s", exc)


def wait_for_arduino_handshake_ack(timeout: float = HANDSHAKE_TIMEOUT_S) -> bool:
    """
    On reception of commands from the Raspberry Pi, whether they are sent by
    runb3.sh or the organ dashboard Python script, the Arduino acknowledges these
    commands to stay synced with the sender.
    The ack is in the form of a MIDI CC message.

    Blocks the calling thread (not the MIDI callback thread, which keeps
    running independently) until that CC is seen on self.midi_in_controls,
    or until *timeout* seconds have elapsed.

    :param timeout: max time to wait, in seconds.
    :return: True if the ack was received in time, False on timeout.
    """
    _arduino_handshake_ack_event.clear()
    logger.info("wait_for_arduino_handshake_ack: waiting up to %.1fs for the ack...", timeout)

    received = _arduino_handshake_ack_event.wait(timeout)

    if received:
        logger.info("wait_for_arduino_handshake_ack: ack received.")
    else:
        logger.error(
            "wait_for_arduino_handshake_ack: timeout after %.1fs -- no ack received "
            "(channel=%d, controller=%d, value=%d).",
            timeout, HANDSHAKE_ACK_CHANNEL, HANDSHAKE_ACK_CONTROLLER, HANDSHAKE_ACK_VALUE,
        )

    return received


def get_mixer() -> alsaaudio.Mixer:
    mixer = alsaaudio.Mixer(control="Digital", cardindex=IQ_AUDIO_CARD_INDEX)
    mixer.setmute(0)
    return mixer


def is_port_connected(port_name: str) -> bool:
    return port_name in mido.get_output_names()


def format_midi_message_for_log(message: mido.Message) -> tuple[str, int, str]:
    """Formate *message* pour le journal MIDI de la page System (voir
    system_status.MidiLogPanel) : (nature courte, canal 1-indexe pour
    affichage humain -- mido utilise 0-15 en interne --, detail). Types non
    geres explicitement (ex. sysex, clock) retombent sur message.type tel
    quel plutot que de planter."""
    channel = getattr(message, "channel", None)
    channel_1indexed = (channel + 1) if channel is not None else 0

    if message.type in ("note_on", "note_off"):
        return "Note", channel_1indexed, f"{message.note} vel={message.velocity}"
    if message.type == "control_change":
        return "CC", channel_1indexed, f"CC{message.control}={message.value}"
    if message.type == "program_change":
        return "PC", channel_1indexed, f"prog={message.program}"
    return message.type, channel_1indexed, ""


def is_midi_program_change(message: mido.Message) -> bool:
    return message.type == "program_change"


def is_vibrato_chorus_value(value: int) -> bool:
    return value in VIBRATO_CHORUS_VALUES


def is_drawbars_fixed_preset_midi_message(message: mido.Message) -> bool:
    """
    Returns True if *message* carries a drawbars fixed preset message.
    Fixed presets are Lower 0-5 and Upper 0-5; they are sent to setBfree as MIDI PC messages
    while Lower A-B and Upper A-B are user drawbars settings sent to setBfree as MIDI CC ones.
    """
    return LOWER_0 <= message.program <= UPPER_5


def get_rpi_ip_address() -> str:
    """
    Returns the Raspberry Pi's primary outbound IP address.
    Uses a UDP connect (no data sent) as a portable way to determine which
    interface would be used to reach the internet.
    Returns ``"unavailable"`` rather than raising if the network is down.
    """
    try:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            s.connect(("8.8.8.8", 80))
            local_ip = s.getsockname()[0]
        logger.info("RPI IP address: %s", local_ip)
        return local_ip
    except OSError as exc:
        logger.warning("Could not determine IP address: %s", exc)
        return "unavailable"


def is_running_on_raspberry_pi() -> bool:
    """Returns True when executing on an ARM64/AArch64 platform (Raspberry Pi)."""
    return platform.machine() in ("arm64", "aarch64")


def is_arduino_handshake_ack(message: mido.Message) -> bool:
    """Returns True if *message* is the Arduino's handshake-ack CC."""
    return (
            message.is_cc()
            and message.channel == HANDSHAKE_ACK_CHANNEL
            and message.control == HANDSHAKE_ACK_CONTROLLER
            and message.value == HANDSHAKE_ACK_VALUE
    )

# ---------------------------------------------------------------------------
# Controller
# ---------------------------------------------------------------------------

class B3Controller:
    """
    Executes commands triggered from the GUI, handles incoming MIDI messages
    from the Arduino DUE (control panel + drawbars) and incoming UDP commands
    from the lower Raspberry Pi.

    Lifecycle
    ---------
    1. Instantiate ``B3Controller`` first (sets up MIDI, encoders, UDP).
    2. Build the ``B3Gui`` and call ``set_gui()`` to wire the two together.
    3. At process exit, ``_close_resources()`` is called automatically via
       ``atexit`` (registered in ``__init__``).
    """

    def __init__(self) -> None:
        # ---- audio / control state (instance attributes, NOT class attributes) ----
        self.volume_value:    int = VOLUME_MIN
        self.reverb_value:    int = REVERB_MIN
        self.overdrive_value: int = OVERDRIVE_MIN
        self.upper_dbars_value: str = "XXXXXXXXX"
        self.lower_dbars_value: str = "XXXXXXXXX"

        # C3 is frequently used by Hammond organ players
        self.vibrato_chorus_value: int = C3

        self.rpi_ip_address: str = "X.X.X.X"

        # ---- GUI back-reference (set later by set_gui()) ----
        self.gui = None

        # ---- MIDI messages received before set_gui() has been called ----
        # The Arduino's initial-state dump can arrive while the GUI is still
        # being built. Those messages are kept here and replayed, in order,
        # by set_gui(). Must exist before midi_setup() registers the callback.
        self._pending_lock = threading.Lock()
        self._pending_midi: list[mido.Message] = []

        # ---- MIDI ports ----
        self.midi_in_controls:    Optional[mido.ports.BaseInput]  = None
        self.b3_virtual_midi_out: Optional[mido.ports.BaseOutput] = None

        # Register cleanup before opening any resource so that a partially-
        # constructed instance is still cleaned up correctly on exit.
        atexit.register(self._close_resources)

        self.midi_setup()

        if is_running_on_raspberry_pi():
            self.mixer = get_mixer()
            self.mixer.setvolume(VOLUME_MIN)

        # Give qpwgraph time to wire the virtual MIDI port to setBfree before
        # sending initial reverb / overdrive values.
        time.sleep(1.0)

        self._send_reverb_change(self.reverb_value)
        self._send_overdrive_change(self.overdrive_value)

        logger.info(
            "Controller created (GUI not yet linked)",
            extra={"class_name": self.__class__.__name__},
        )

    # ------------------------------------------------------------------
    # MIDI setup
    # ------------------------------------------------------------------

    def midi_setup(self) -> None:
        """
        Opens the single ALSA MIDI input port bridged from the Arduino DUE by
        ttymidi, plus a virtual output port for setBfree.

        With the unified DUE architecture all organ signals arrive at the same
        port; the former TTY_MIDI_CONTROLS / TTY_MIDI_DRAWBARS split was only
        needed with two separate Arduinos.
        """
        available_inputs = mido.get_input_names()
        matched = [p for p in available_inputs if p.startswith(ALSA_MIDI_PORT_NAME)]

        if not matched:
            logger.warning(
                "MIDI input port '%s' not found. Available ports: %s",
                ALSA_MIDI_PORT_NAME, available_inputs,
                extra={"class_name": self.__class__.__name__},
            )
        else:
            self.midi_in_controls = mido.open_input(matched[0])
            self.midi_in_controls.callback = self.on_midi_message
            logger.info(
                "Opened MIDI input: %s", matched[0],
                extra={"class_name": self.__class__.__name__},
            )

        self.b3_virtual_midi_out = mido.open_output("B3_Virtual_MIDI_Port", virtual=True)

    # ------------------------------------------------------------------
    # Unified MIDI input callback
    # ------------------------------------------------------------------

    def on_midi_message(self, message: mido.Message) -> None:
        """
        Entry point of every incoming MIDI message from the Arduino DUE
        (mido callback thread).

        While the GUI is not wired yet (see set_gui()), messages are kept in
        a pending list instead of being dropped, and replayed in order by
        set_gui(). Otherwise they are dispatched right away.
        """
        with self._pending_lock:
            if self.gui is None:
                self._pending_midi.append(message)
                return

        self._dispatch_midi_message(message)

    def _dispatch_midi_message(self, message: mido.Message) -> None:
        """
        Dispatches one MIDI message from the Arduino DUE. The GUI must be wired.

        Control Change  → ovrdrv, vib. upper/lower, vib./chorus, perc. settings, Leslie, expr. pedal or drawbar move.
        Program Change  → drawbars preset activation.
        """
        # Journal MIDI de la page System (voir system_status.MidiLogPanel)
        # -- TOUS les messages recus sur ce port, pas seulement ceux geres
        # ci-dessous, pour un journal fidele a ce qui arrive reellement.
        # Signal Qt (thread-safe) : ce callback tourne sur le thread propre
        # de mido, pas le thread GUI -- jamais toucher le widget
        # directement ici.
        kind, channel, detail = format_midi_message_for_log(message)
        self.gui.midi_message_received.emit(kind, channel, detail)

        try:
            if message.is_cc():
                self.handle_control_change(message)

            elif is_midi_program_change(message):
                self.handle_program_change(message)

        except Exception:
            logger.exception(
                "Unhandled error processing MIDI message %s", message,
                extra={"class_name": self.__class__.__name__},
            )

    def handle_control_change(self, message: mido.Message) -> None:

        if DRAWBAR16 <= message.control <= DRAWBAR1:
            self.update_single_drawbar_display(message)

        elif message.control == VIBRATO_CHORUS_CTRL:
            self.display_vib_chrs_callback(message)

        elif message.control == PERC_ENABLE_CTRL and message.value == PERCUSSION_ON:
            self.gui.set_percussion_active(True)

        elif message.control == PERC_ENABLE_CTRL and message.value == PERCUSSION_OFF:
            self.gui.set_percussion_active(False)

        elif is_arduino_handshake_ack(message):
            _arduino_handshake_ack_event.set()

    def handle_program_change(self, message: mido.Message) -> None:
        logger.info("handle_program_change")

        if is_drawbars_fixed_preset_midi_message(message):
            self.update_drawbars_set_display(message)

    def display_vib_chrs_callback(self, message: mido.Message) -> None:
        """
        Updates the Vibrato/Chorus indicator on screen.
        """
        self.vibrato_chorus_value = message.value
        self.gui.update_vibrato_chorus_display(self.vibrato_chorus_value)

    def update_single_drawbar_display(self, message: mido.Message) -> None:
        """
        Updates the drawbar position string displayed on screen after a single
        drawbar is moved.  Bass drawbars (channel 2) are not shown.
        """
        drawbar_idx = message.control - DRAWBAR16
        drawbar_pos = _DRAWBAR_VALUE_TO_POS.get(message.value)
        if drawbar_pos is None:
            logger.warning(
                "Unknown drawbar MIDI value %d for controller %d",
                message.value, message.control,
                extra={"class_name": self.__class__.__name__},
            )
            return

        if message.channel == UPPER_MIDI_CHNL:
            self.upper_dbars_value = (
                self.upper_dbars_value[:drawbar_idx]
                + str(drawbar_pos)
                + self.upper_dbars_value[drawbar_idx + 1:]
            )
            self.gui.update_upper_drawbars_display(self.upper_dbars_value)

        elif message.channel == LOWER_MIDI_CHNL:
            self.lower_dbars_value = (
                self.lower_dbars_value[:drawbar_idx]
                + str(drawbar_pos)
                + self.lower_dbars_value[drawbar_idx + 1:]
            )
            self.gui.update_lower_drawbars_display(self.lower_dbars_value)

    def update_drawbars_set_display(self, message: mido.Message) -> None:
        """
        Updates the drawbars position string after a preset is activated.
        Programs 1-6 → lower presets; programs 7-12 → upper presets.
        """
        prog = message.program

        if 1 <= prog <= len(LOWER_DRAWBARS_SETTINGS):
            self.lower_dbars_value = LOWER_DRAWBARS_SETTINGS[prog - 1]
            self.gui.update_lower_drawbars_display(self.lower_dbars_value)

        elif len(LOWER_DRAWBARS_SETTINGS) + 1 <= prog <= len(LOWER_DRAWBARS_SETTINGS) + len(UPPER_DRAWBARS_SETTINGS):
            self.upper_dbars_value = UPPER_DRAWBARS_SETTINGS[prog - 7]
            self.gui.update_upper_drawbars_display(self.upper_dbars_value)

        else:
            logger.warning(
                "Program Change %d outside expected drawbars preset range.", prog,
                extra={"class_name": self.__class__.__name__},
            )

    # ------------------------------------------------------------------
    # GUI wiring
    # ------------------------------------------------------------------

    def set_gui(self, gui) -> None:
        # The replay is done under the lock so that a live message received
        # meanwhile (it waits on the lock in on_midi_message()) is handled
        # after the older, buffered ones: the order is preserved.
        with self._pending_lock:
            self.gui = gui
            pending, self._pending_midi = self._pending_midi, []
            for message in pending:
                self._dispatch_midi_message(message)

        logger.info(
            "Controller linked with GUI (%d buffered MIDI message(s) replayed)",
            len(pending),
            extra={"class_name": self.__class__.__name__},
        )

    def get_upper_dbars_value(self) -> str:
        return self.upper_dbars_value

    def get_lower_dbars_value(self) -> str:
        return self.lower_dbars_value

    # ------------------------------------------------------------------
    # Volume/Reverb/Overdrive -- pilotes depuis le geste de glisser sur le
    # bouton rotatif GUI (knobs.RotaryKnob.valueChanged), qui remplace les
    # 3 encodeurs rotatifs physiques (voir decisions.md). Le bouton GUI met
    # deja a jour son propre affichage en interne pendant le glisser -- pas
    # besoin de le repousser vers lui ici, contrairement a l'ancien flux
    # (encodeur physique -> controleur calcule -> controleur POUSSE vers le
    # bouton GUI).
    # ------------------------------------------------------------------

    def on_volume_knob_changed(self, progress: float) -> None:
        self.volume_value = get_volume_from_progress(progress)
        self.mixer.setvolume(self.volume_value)

    def on_reverb_knob_changed(self, progress: float) -> None:
        self.reverb_value = max(REVERB_MIN, min(REVERB_MAX, round(progress * REVERB_MAX)))
        self._send_reverb_change(self.reverb_value)

    def _send_reverb_change(self, value: int) -> None:
        cc = mido.Message("control_change", channel=0, control=REVERB_MIDI_CONTROL, value=value)
        self.b3_virtual_midi_out.send(cc)

    def on_overdrive_knob_changed(self, progress: float) -> None:
        self.overdrive_value = max(OVERDRIVE_MIN, min(OVERDRIVE_MAX, round(progress * OVERDRIVE_MAX)))
        self._send_overdrive_change(self.overdrive_value)

    def _send_overdrive_change(self, value: int) -> None:
        cc = mido.Message("control_change", channel=0, control=OVERDRIVE_MIDI_CONTROL, value=value)
        self.b3_virtual_midi_out.send(cc)

    # ------------------------------------------------------------------
    # Shutdown
    # ------------------------------------------------------------------

    def shutdown_organ(self) -> None:
        """
        Sends shutdown signal to Arduino, halts the system, then destroys GUI.
        """
        logger.info("Shutting down...", extra={"class_name": self.__class__.__name__})
        send_arduino_cmd(SHUTDOWN_CMD)
        send_lower_pi_shutdown()

        if self.gui is not None:
            self.gui.shutdown_sequence_done.clear()
            self.gui.show_shutdown_sequence_requested.emit()
            # Blocks this thread (the button's one) until the end of sequence
            # (6s), with a security margin for the case where the Qt thread would be
            # abnormally slow -- we do not want to block forever here.
            self.gui.shutdown_sequence_done.wait(timeout=8.0)

        # Les dernieres lignes de log doivent etre sur la carte SD AVANT
        # l'extinction : on vide les handlers puis on force l'ecriture disque.
        logging.shutdown()
        os.sync()

        result = subprocess.run(["sudo", "shutdown", "-h", "now"], check=False)
        if result.returncode != 0:
            logger.error("shutdown command failed (return code %d)", result.returncode)

        if self.gui is not None:
            self.gui.destroy()
            
    # ------------------------------------------------------------------
    # Reset
    # ------------------------------------------------------------------

    def reset_organ(self) -> None:
        """
        Sends reset signal to Arduino, followed by the sync. byte.
        """
        logger.info("Resetting Arduino Due...", extra={"class_name": self.__class__.__name__})
        send_arduino_cmd(RESET_CMD)
        if wait_for_arduino_handshake_ack():
            sleep(1.0)
            send_arduino_sync_byte()
            if self.gui is not None:
                self.gui.reset_bank_selection()


    # ------------------------------------------------------------------
    # Cleanup
    # ------------------------------------------------------------------

    def _close_resources(self) -> None:
        """
        Closes all MIDI ports.  Registered with ``atexit`` in ``__init__`` so
        it runs exactly once at interpreter exit.

        Each resource is checked for ``None`` because ``__init__`` may have
        raised before every resource was successfully opened.
        """
        logger.info("Closing resources...", extra={"class_name": self.__class__.__name__})

        for port in (self.midi_in_controls, self.b3_virtual_midi_out):
            if port is not None:
                try:
                    if hasattr(port, "callback"):
                        port.callback = None
                    port.close()
                except Exception:
                    logger.exception("Error closing MIDI port %s", port)
