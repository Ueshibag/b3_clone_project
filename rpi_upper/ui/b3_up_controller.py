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
import platform
import socket
import subprocess
import threading
import time
from time import sleep
from typing import Optional
import alsaaudio
import mido
from gpiozero import Button, RotaryEncoder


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
# Raspberry Pi GPIO pins (BCM numbering)
# ---------------------------------------------------------------------------
VOLUME_A    = 23
VOLUME_B    = 24
REVERB_A    = 25
REVERB_B    = 26
OVERDRIVE_A = 16
OVERDRIVE_B = 17
SHUT_DOWN   = 27   # push button on the Overdrive encoder shaft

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

REVERB_MIN    = 2    # non-zero: avoids audio cracks at very low values
REVERB_MAX    = 127
REVERB_STEP   = 1

OVERDRIVE_MIN  = 0
OVERDRIVE_MAX  = 127
OVERDRIVE_STEP = 1

# ---------------------------------------------------------------------------
# Percussion MIDI program numbers (from setBfree default.pgm)
# ---------------------------------------------------------------------------
PERCUSSION_OFF = 32
PERCUSSION_ON = 33

# ---------------------------------------------------------------------------
# Vibrato / Chorus MIDI program numbers (from setBfree default.pgm)
# ---------------------------------------------------------------------------
V1 = 42
C1 = 43
V2 = 44
C2 = 45
V3 = 46
C3 = 47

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
RESET_MAX_S = 2.0  # <= 2s -> reset, > 2s -> shutdown
SYNC_BYTE = "X"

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
# UDP bridge between the two Raspberry Pis
# ---------------------------------------------------------------------------
UDP_IP   = "192.168.0.105"   # RPI-UP address (receives UDP from RPI-LO)
UDP_PORT = 5005

# ---------------------------------------------------------------------------
# MIDI messages types
# ---------------------------------------------------------------------------
MIDI_PROGRAM_CHANGE = "program_change"
MIDI_CONTROL_CHANGE = "control_change"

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


def is_midi_program_change(message: mido.Message) -> bool:
    """ Returns True if MIDI *message* type is Program Change. """
    return message.type == "program_change"


def is_vibrato_chorus_midi_message(message: mido.Message) -> bool:
    """ Returns True if *message* carries a Vibrato/Chorus program number. """
    return V1 <= message.program <= C3


def is_vibrato_chorus_midi_program(program: int) -> bool:
    """ Returns True if *program* is a Vibrato/Chorus program number. """
    return V1 <= program <= C3


def is_percussion_on_midi_message(message: mido.Message) -> bool:
    """ Returns True if *message* carries a Percussion ON program number. """
    return message.program == PERCUSSION_ON


def is_percussion_off_midi_message(message: mido.Message) -> bool:
    """ Returns True if *message* carries a Percussion OFF program number. """
    return message.program == PERCUSSION_OFF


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
        # C2 is a safe default: index = value - C2 is always >= 0 for any VC value.
        self.vibrato_chorus_program: int = C2
        self.rpi_ip_address: str = "X.X.X.X"

        # ---- GUI back-reference (set later by set_gui()) ----
        self.gui = None

        # ---- MIDI ports ----
        self.midi_in_controls:    Optional[mido.ports.BaseInput]  = None
        self.b3_virtual_midi_out: Optional[mido.ports.BaseOutput] = None
        self.bb_virtual_midi_out: Optional[mido.ports.BaseOutput] = None

        # ---- UDP socket ----
        self.sock: Optional[socket.socket] = None

        # Register cleanup before opening any resource so that a partially-
        # constructed instance is still cleaned up correctly on exit.
        atexit.register(self._close_resources)

        self.midi_setup()

        if is_running_on_raspberry_pi():
            self.mixer = get_mixer()
            self.mixer.setvolume(VOLUME_MIN)

            self.volume_encoder = RotaryEncoder(VOLUME_A, VOLUME_B, max_steps=VOLUME_MAX)
            self.volume_encoder.when_rotated_clockwise         = self._volume_up
            self.volume_encoder.when_rotated_counter_clockwise = self._volume_down

            self.reverb_encoder = RotaryEncoder(REVERB_A, REVERB_B, max_steps=REVERB_MAX)
            self.reverb_encoder.when_rotated_clockwise         = self._reverb_up
            self.reverb_encoder.when_rotated_counter_clockwise = self._reverb_down

            self.overdrive_encoder = RotaryEncoder(
                OVERDRIVE_A, OVERDRIVE_B, max_steps=OVERDRIVE_MAX
            )
            self.overdrive_encoder.when_rotated_clockwise         = self._overdrive_up
            self.overdrive_encoder.when_rotated_counter_clockwise = self._overdrive_down

            self.shut_down_button = Button(pin=SHUT_DOWN, pull_up=False,
                                           hold_time=RESET_MAX_S, hold_repeat=False)
            self._button_held_triggered = False

            self.shut_down_button.when_pressed = self._on_shutdown_button_pressed
            self.shut_down_button.when_released = self._on_shutdown_button_released
            self.shut_down_button.when_held = self._on_shutdown_button_held

        # Give qpwgraph time to wire the virtual MIDI port to setBfree before
        # sending initial reverb / overdrive values.
        time.sleep(1.0)

        self._send_reverb_change(self.reverb_value)
        self._send_overdrive_change(self.overdrive_value)

        # TODO : uncomment the following on RPI
        # self._start_udp_receiver()

        logger.info(
            "Controller created (GUI not yet linked)",
            extra={"class_name": self.__class__.__name__},
        )

    def _on_shutdown_button_pressed(self):
        self._button_held_triggered = False

    def _on_shutdown_button_held(self):
        # gpiozero fires this the instant the button has been held
        # continuously for RESET_MAX_S seconds -- no need to wait for release.
        self._button_held_triggered = True
        self._shutdown_organ()

    def _on_shutdown_button_released(self):
        if self._button_held_triggered:
            return  # already handled by _on_shutdown_button_held
        self._reset_organ()

    # ------------------------------------------------------------------
    # MIDI setup
    # ------------------------------------------------------------------

    def midi_setup(self) -> None:
        """
        Opens the single ALSA MIDI input port bridged from the Arduino DUE by
        ttymidi, plus two virtual output ports for setBfree and BackupBand.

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
        self.bb_virtual_midi_out = mido.open_output("BB_Virtual_MIDI_Port", virtual=True)

    # ------------------------------------------------------------------
    # Unified MIDI input callback
    # ------------------------------------------------------------------

    def on_midi_message(self, message: mido.Message) -> None:
        """
        Dispatches every incoming MIDI message from the Arduino DUE.

        Control Change  → drawbar move.
        Program Change  → vibrato/chorus selection OR drawbars preset activation.
        """
        if self.gui is None:
            return   # GUI not yet wired; ignore messages during startup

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
        elif is_arduino_handshake_ack(message):
            _arduino_handshake_ack_event.set()

    def handle_program_change(self, message: mido.Message) -> None:
        logger.info("handle_program_change")
        if is_vibrato_chorus_midi_message(message):
            self.display_vib_chrs_callback(message)
        elif is_drawbars_fixed_preset_midi_message(message):
            self.update_drawbars_set_display(message)
        elif is_percussion_on_midi_message(message):
            self.gui.set_percussion_active(True)
        elif is_percussion_off_midi_message(message):
            self.gui.set_percussion_active(False)

    def display_vib_chrs_callback(self, message: mido.Message) -> None:
        """
        Updates the Vibrato/Chorus indicator on screen.
        """
        self.vibrato_chorus_program = message.program
        self.gui.update_vibrato_chorus_display(message.program)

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
    # UDP bridge (RPI-LO → RPI-UP)
    # ------------------------------------------------------------------

    def _start_udp_receiver(self, host: str = UDP_IP, port: int = UDP_PORT) -> None:
        """Binds the UDP socket and starts the receiver thread."""
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.bind((host, port))
        threading.Thread(
            target=self.decode_incoming_udp_messages, daemon=True, name="udp-receiver"
        ).start()
        logger.info(
            "Listening for UDP messages on %s:%d", host, port,
            extra={"class_name": self.__class__.__name__},
        )

    def decode_incoming_udp_messages(self) -> None:
        """
        Receives UDP messages from RPI-LO and translates them into MIDI
        messages forwarded to BackupBand.

        Recoverable errors (malformed payload, unknown command type) are logged
        and the loop continues.  The loop only exits when the socket is closed
        at shutdown (OSError).
        """
        while True:
            try:
                raw, addr = self.sock.recvfrom(1024)
            except OSError:
                break   # socket closed during shutdown

            try:
                text  = raw.decode("utf-8").strip()
                parts = text.split()
                msg_type = parts[0] if parts else ""

                logger.info(
                    "UDP from %s: %s", addr, text,
                    extra={"class_name": self.__class__.__name__},
                )

                if msg_type == MIDI_PROGRAM_CHANGE and len(parts) >= 3:
                    self.bb_virtual_midi_out.send(
                        mido.Message(MIDI_PROGRAM_CHANGE,
                                     program=int(parts[1]), channel=int(parts[2]))
                    )
                elif msg_type == MIDI_CONTROL_CHANGE and len(parts) >= 4:
                    self.bb_virtual_midi_out.send(
                        mido.Message(MIDI_CONTROL_CHANGE,
                                     control=int(parts[1]),
                                     value=int(parts[2]),
                                     channel=int(parts[3]))
                    )
                else:
                    logger.warning(
                        "Unrecognised UDP message: %r", text,
                        extra={"class_name": self.__class__.__name__},
                    )

            except (ValueError, IndexError) as exc:
                logger.error(
                    "Malformed UDP payload %r: %s", raw, exc,
                    extra={"class_name": self.__class__.__name__},
                )
            except Exception:
                logger.exception(
                    "Unexpected error processing UDP packet",
                    extra={"class_name": self.__class__.__name__},
                )

    # ------------------------------------------------------------------
    # GUI wiring
    # ------------------------------------------------------------------

    def set_gui(self, gui) -> None:
        self.gui = gui
        logger.info("Controller linked with GUI", extra={"class_name": self.__class__.__name__})

    def get_upper_dbars_value(self) -> str:
        return self.upper_dbars_value

    def get_lower_dbars_value(self) -> str:
        return self.lower_dbars_value

    # ------------------------------------------------------------------
    # Volume
    # ------------------------------------------------------------------

    def _volume_up(self) -> None:
        if self.volume_value < VOLUME_MAX:
            self.volume_value += VOLUME_STEP
            self.gui.volume_progress.set(get_progress_from_volume(self.volume_value))
            self.mixer.setvolume(self.volume_value)

    def _volume_down(self) -> None:
        if self.volume_value > VOLUME_MIN:
            self.volume_value -= VOLUME_STEP
            self.gui.volume_progress.set(get_progress_from_volume(self.volume_value))
            self.mixer.setvolume(self.volume_value)

    # ------------------------------------------------------------------
    # Reverb
    # ------------------------------------------------------------------

    def _reverb_up(self) -> None:
        if self.reverb_value < REVERB_MAX:
            self.reverb_value += REVERB_STEP
            self.gui.reverb_progress.set(self.reverb_value / REVERB_MAX)
            self._send_reverb_change(self.reverb_value)

    def _reverb_down(self) -> None:
        if self.reverb_value > REVERB_MIN:
            self.reverb_value -= REVERB_STEP
            self.gui.reverb_progress.set(self.reverb_value / REVERB_MAX)
            self._send_reverb_change(self.reverb_value)

    def _send_reverb_change(self, value: int) -> None:
        cc = mido.Message("control_change", channel=0, control=REVERB_MIDI_CONTROL, value=value)
        self.b3_virtual_midi_out.send(cc)

    # ------------------------------------------------------------------
    # Overdrive
    # ------------------------------------------------------------------

    def _overdrive_up(self) -> None:
        if self.overdrive_value < OVERDRIVE_MAX:
            self.overdrive_value += OVERDRIVE_STEP
            self.gui.overdrive_progress.set(self.overdrive_value / OVERDRIVE_MAX)
            self._send_overdrive_change(self.overdrive_value)

    def _overdrive_down(self) -> None:
        if self.overdrive_value > OVERDRIVE_MIN:
            self.overdrive_value -= OVERDRIVE_STEP
            self.gui.overdrive_progress.set(self.overdrive_value / OVERDRIVE_MAX)
            self._send_overdrive_change(self.overdrive_value)

    def _send_overdrive_change(self, value: int) -> None:
        cc = mido.Message("control_change", channel=0, control=OVERDRIVE_MIDI_CONTROL, value=value)
        self.b3_virtual_midi_out.send(cc)

    # ------------------------------------------------------------------
    # Shutdown
    # ------------------------------------------------------------------

    def _shutdown_organ(self) -> None:
        """
        Sends shutdown signal to Arduino, halts the system, then destroys GUI.
        """
        logger.info("Shutting down...", extra={"class_name": self.__class__.__name__})
        send_arduino_cmd(SHUTDOWN_CMD)

        if self.gui is not None:
            self.gui.shutdown_sequence_done.clear()
            self.gui.show_shutdown_sequence_requested.emit()
            # Blocks this thread (the button's one) until the end of sequence
            # (6s), with a security margin for the case where the Qt thread would be
            # abnormally slow -- we do not want to block forever here.
            self.gui.shutdown_sequence_done.wait(timeout=8.0)

        result = subprocess.run(["sudo", "shutdown", "-h", "now"], check=False)
        if result.returncode != 0:
            logger.error("shutdown command failed (return code %d)", result.returncode)

        if self.gui is not None:
            self.gui.destroy()
            
    # ------------------------------------------------------------------
    # Reset
    # ------------------------------------------------------------------

    def _reset_organ(self) -> None:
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
        Closes all MIDI ports and the UDP socket.  Registered with ``atexit``
        in ``__init__`` so it runs exactly once at interpreter exit.

        Each resource is checked for ``None`` because ``__init__`` may have
        raised before every resource was successfully opened.
        """
        logger.info("Closing resources...", extra={"class_name": self.__class__.__name__})

        for port in (self.midi_in_controls, self.b3_virtual_midi_out, self.bb_virtual_midi_out):
            if port is not None:
                try:
                    if hasattr(port, "callback"):
                        port.callback = None
                    port.close()
                except Exception:
                    logger.exception("Error closing MIDI port %s", port)

        if self.sock is not None:
            try:
                self.sock.close()
            except OSError:
                pass
