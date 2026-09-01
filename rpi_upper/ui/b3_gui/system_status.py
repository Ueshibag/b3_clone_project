"""
b3_gui/system_status.py

Panneaux de diagnostic pour la page System (Pi upper) -- meme look vintage
que la page Registrations (RoundedIvoryFrame + PlateTitle), voir decision
utilisateur :

- MidiLogPanel   : 10 derniers messages MIDI recus sur le port Arduino
                   (canal + nature : Note/CC/PC), alimente en direct par le
                   signal B3Gui.midi_message_received (emis depuis
                   b3_up_controller.on_midi_message).
- ProcessStatusPanel : LED verte/rouge par process audio (setBfree,
                   arranger_engine, FluidSynth), verifie par pgrep -x
                   (memes noms de process que ceux deja utilises par
                   stopb3.sh -- coherence avec l'existant).
- SystemStatsPanel : charge CPU (/proc/loadavg) + temperature
                   (/sys/class/thermal/thermal_zone0/temp).
- VolumePanel    : volume ALSA "Master" actuel (amixer sget Master, meme
                   controle et meme respect de MASTER_VOLUME_CARD que
                   b3_lib.sh -- coherence avec le mecanisme de rampe de
                   demarrage deja en place).

ProcessStatusPanel/SystemStatsPanel/VolumePanel exposent chacun une methode
refresh() ; l'appelant (B3Gui._build_system_tab) est responsable du QTimer
periodique qui les appelle -- ces classes ne demarrent aucun minuteur
elles-memes.
"""

from __future__ import annotations

import os
import subprocess
from collections import deque
from typing import Optional

from PySide6.QtCore import Qt
from PySide6.QtWidgets import QWidget, QVBoxLayout, QHBoxLayout, QLabel, QGridLayout

from .theme import sc, vintage_font, PAL
from .common_widgets import PlateTitle, RoundedIvoryFrame
from .led_indicator import LedIndicator

MIDI_LOG_MAX_LINES = 10

# Memes noms de process que stopb3.sh (pgrep -x) -- coherence avec
# l'existant plutot qu'une nouvelle heuristique de detection.
_MONITORED_PROCESSES = [
    ("setBfree", "setBfree"),
    ("arranger_engine", "Arrangeur"),
    ("fluidsynth", "FluidSynth"),
]


def _process_is_running(process_name: str) -> bool:
    try:
        result = subprocess.run(
            ["pgrep", "-x", process_name],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=2,
        )
        return result.returncode == 0
    except (subprocess.TimeoutExpired, OSError):
        return False


def _read_cpu_load() -> Optional[float]:
    """Charge moyenne 1 minute (/proc/loadavg, premier champ) -- None si
    illisible (ex. pas sous Linux, environnement de test)."""
    try:
        with open("/proc/loadavg", "r", encoding="utf-8") as f:
            return float(f.read().split()[0])
    except (OSError, ValueError, IndexError):
        return None


def _read_cpu_temperature_c() -> Optional[float]:
    """Temperature CPU en degres Celsius (chemin standard Raspberry Pi OS,
    millidegres) -- None si illisible."""
    try:
        with open("/sys/class/thermal/thermal_zone0/temp", "r", encoding="utf-8") as f:
            return int(f.read().strip()) / 1000.0
    except (OSError, ValueError):
        return None


def _read_alsa_master_volume_pct() -> Optional[int]:
    """Volume ALSA du controle "Master" (amixer sget Master) -- meme
    controle et meme respect de MASTER_VOLUME_CARD que set_master_volume/
    ramp_master_volume dans b3_lib.sh (voir ce fichier), pour rester
    coherent avec la rampe de demarrage deja en place. None si illisible
    (ex. controle absent, amixer indisponible)."""
    card = os.environ.get("MASTER_VOLUME_CARD", "").strip()
    cmd = ["amixer"]
    if card:
        cmd += ["-c", card]
    cmd += ["sget", "Master"]
    try:
        result = subprocess.run(cmd, capture_output=True, text=True, timeout=2)
        if result.returncode != 0:
            return None
        import re
        match = re.search(r"(\d+)%", result.stdout)
        return int(match.group(1)) if match else None
    except (subprocess.TimeoutExpired, OSError):
        return None


class MidiLogPanel(RoundedIvoryFrame):
    """10 dernieres lignes (la plus recente en haut), alimentees par
    add_message() -- voir B3Gui.midi_message_received (signal Qt, thread-
    safe : le port MIDI est lu sur son propre thread par mido, pas le
    thread GUI -- voir b3_up_controller.on_midi_message)."""

    def __init__(self, parent: Optional[QWidget] = None) -> None:
        super().__init__(parent)
        self._messages: deque[str] = deque(maxlen=MIDI_LOG_MAX_LINES)

        outer = QVBoxLayout(self)
        outer.setContentsMargins(sc(16), sc(12), sc(16), sc(12))
        outer.setSpacing(sc(6))
        outer.addWidget(PlateTitle("MIDI IN"))

        self._line_labels: list[QLabel] = []
        line_font = vintage_font(sc(12))
        for _ in range(MIDI_LOG_MAX_LINES):
            lbl = QLabel("")
            lbl.setFont(line_font)
            lbl.setStyleSheet(f"color: {PAL.CREAM.name()};")
            outer.addWidget(lbl)
            self._line_labels.append(lbl)
        outer.addStretch(1)

    def add_message(self, kind: str, channel: int, detail: str) -> None:
        self._messages.appendleft(f"{kind:<5} ch{channel:<3} {detail}")
        for lbl, text in zip(self._line_labels, self._messages):
            lbl.setText(text)


class ProcessStatusPanel(RoundedIvoryFrame):
    """LED verte/rouge par process surveille -- voir _MONITORED_PROCESSES."""

    def __init__(self, parent: Optional[QWidget] = None) -> None:
        super().__init__(parent)
        outer = QVBoxLayout(self)
        outer.setContentsMargins(sc(16), sc(12), sc(16), sc(12))
        outer.setSpacing(sc(10))
        outer.addWidget(PlateTitle("PROCESSUS"))

        label_font = vintage_font(sc(13))
        self._leds: list[tuple[str, LedIndicator]] = []
        for process_name, display_name in _MONITORED_PROCESSES:
            row = QHBoxLayout()
            row.setSpacing(sc(10))
            led = LedIndicator(color="green", diameter=16)
            lbl = QLabel(display_name)
            lbl.setFont(label_font)
            lbl.setStyleSheet(f"color: {PAL.CREAM.name()};")
            row.addWidget(led)
            row.addWidget(lbl)
            row.addStretch(1)
            outer.addLayout(row)
            self._leds.append((process_name, led))
        outer.addStretch(1)

    def refresh(self) -> None:
        for process_name, led in self._leds:
            led.set_on(_process_is_running(process_name))


class SystemStatsPanel(RoundedIvoryFrame):
    """Charge CPU + temperature -- voir _read_cpu_load/_read_cpu_temperature_c."""

    def __init__(self, parent: Optional[QWidget] = None) -> None:
        super().__init__(parent)
        outer = QVBoxLayout(self)
        outer.setContentsMargins(sc(16), sc(12), sc(16), sc(12))
        outer.setSpacing(sc(10))
        outer.addWidget(PlateTitle("SYSTEME"))

        value_font = vintage_font(sc(13))
        self.cpu_load_label = QLabel("--")
        self.cpu_temp_label = QLabel("--")
        for caption, value_label in [
            ("Charge CPU :", self.cpu_load_label),
            ("Temperature :", self.cpu_temp_label),
        ]:
            row = QHBoxLayout()
            row.setSpacing(sc(8))
            cap = QLabel(caption)
            cap.setFont(value_font)
            cap.setStyleSheet(f"color: {PAL.CREAM.name()};")
            value_label.setFont(value_font)
            value_label.setStyleSheet(f"color: {PAL.AMBER.name()};")
            row.addWidget(cap)
            row.addWidget(value_label)
            row.addStretch(1)
            outer.addLayout(row)
        outer.addStretch(1)

    def refresh(self) -> None:
        load = _read_cpu_load()
        self.cpu_load_label.setText(f"{load:.2f}" if load is not None else "n/d")

        temp = _read_cpu_temperature_c()
        self.cpu_temp_label.setText(f"{temp:.1f} °C" if temp is not None else "n/d")


class VolumePanel(RoundedIvoryFrame):
    """Volume ALSA "Master" actuel -- voir _read_alsa_master_volume_pct."""

    def __init__(self, parent: Optional[QWidget] = None) -> None:
        super().__init__(parent)
        outer = QVBoxLayout(self)
        outer.setContentsMargins(sc(16), sc(12), sc(16), sc(12))
        outer.setSpacing(sc(10))
        outer.addWidget(PlateTitle("VOLUME"))

        row = QHBoxLayout()
        row.setSpacing(sc(8))
        cap = QLabel("Master :")
        cap.setFont(vintage_font(sc(13)))
        cap.setStyleSheet(f"color: {PAL.CREAM.name()};")
        self.volume_label = QLabel("--")
        self.volume_label.setFont(vintage_font(sc(13)))
        self.volume_label.setStyleSheet(f"color: {PAL.AMBER.name()};")
        row.addWidget(cap)
        row.addWidget(self.volume_label)
        row.addStretch(1)
        outer.addLayout(row)
        outer.addStretch(1)

    def refresh(self) -> None:
        pct = _read_alsa_master_volume_pct()
        self.volume_label.setText(f"{pct}%" if pct is not None else "n/d")


class NetworkPanel(RoundedIvoryFrame):
    """Adresse IP -- reprend le contenu de l'ancienne page System (simple
    QLabel sans cadre), desormais dans le meme style vintage que le reste
    de cette page. Valeur figee a la construction (comme avant), pas
    rafraichie periodiquement -- l'IP ne change normalement pas en cours de
    session."""

    def __init__(self, ip_address: str, parent: Optional[QWidget] = None) -> None:
        super().__init__(parent)
        outer = QVBoxLayout(self)
        outer.setContentsMargins(sc(16), sc(12), sc(16), sc(12))
        outer.setSpacing(sc(10))
        outer.addWidget(PlateTitle("RESEAU"))

        row = QHBoxLayout()
        row.setSpacing(sc(8))
        cap = QLabel("Adresse IP :")
        cap.setFont(vintage_font(sc(13)))
        cap.setStyleSheet(f"color: {PAL.CREAM.name()};")
        self.ip_label = QLabel(ip_address)
        self.ip_label.setFont(vintage_font(sc(13)))
        self.ip_label.setStyleSheet(f"color: {PAL.AMBER.name()};")
        row.addWidget(cap)
        row.addWidget(self.ip_label)
        row.addStretch(1)
        outer.addLayout(row)
        outer.addStretch(1)


def build_system_status_grid(ip_address: str) -> tuple[QGridLayout, MidiLogPanel,
                                                          ProcessStatusPanel, SystemStatsPanel,
                                                          VolumePanel]:
    """Construit la grille complete de la page System : MIDI IN (grande,
    colonne de gauche, sur 2 lignes) + PROCESSUS/SYSTEME/VOLUME/RESEAU
    (colonne de droite, 2x2). Renvoie le layout et les panneaux qui ont
    besoin d'etre rafraichis periodiquement par l'appelant (voir
    B3Gui._build_system_tab)."""
    grid = QGridLayout()
    grid.setHorizontalSpacing(sc(20))
    grid.setVerticalSpacing(sc(16))

    midi_panel = MidiLogPanel()
    process_panel = ProcessStatusPanel()
    stats_panel = SystemStatsPanel()
    volume_panel = VolumePanel()
    network_panel = NetworkPanel(ip_address)

    grid.addWidget(midi_panel, 0, 0, 2, 1)
    grid.addWidget(process_panel, 0, 1)
    grid.addWidget(network_panel, 0, 2)
    grid.addWidget(stats_panel, 1, 1)
    grid.addWidget(volume_panel, 1, 2)

    grid.setColumnStretch(0, 2)
    grid.setColumnStretch(1, 1)
    grid.setColumnStretch(2, 1)

    return grid, midi_panel, process_panel, stats_panel, volume_panel
