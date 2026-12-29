"""Tests du client OSC -- exécutables sans PySide6 GUI (juste QObject/Signal,
pas de QApplication), avec de vrais échanges réseau en boucle locale."""

from __future__ import annotations

import threading
import time

import pytest
from PySide6.QtCore import QCoreApplication
from pythonosc.dispatcher import Dispatcher
from pythonosc.osc_server import ThreadingOSCUDPServer
from pythonosc.udp_client import SimpleUDPClient

from dashboard_ui.osc_client import ArrangerOscClient


# QCoreApplication est nécessaire pour que les connexions Qt "queued"
# (cross-thread, utilisées par les Signal émis depuis le thread du serveur
# OSC) puissent être délivrées via processEvents() dans les tests.
@pytest.fixture(scope="module", autouse=True)
def qt_app():
    app = QCoreApplication.instance() or QCoreApplication([])
    yield app


class _RawCollector:
    """Receveur OSC brut (sans ArrangerOscClient), pour vérifier les
    commandes sortantes indépendamment du client testé."""

    def __init__(self, port: int) -> None:
        self.messages: list[tuple[str, tuple]] = []
        self._lock = threading.Lock()
        dispatcher = Dispatcher()
        dispatcher.set_default_handler(self._on_message)
        self._server = ThreadingOSCUDPServer(("127.0.0.1", port), dispatcher)
        self._thread = threading.Thread(target=self._server.serve_forever, daemon=True)
        self._thread.start()

    def _on_message(self, address: str, *args) -> None:
        with self._lock:
            self.messages.append((address, args))

    def wait_for_count(self, count: int, timeout: float = 2.0) -> bool:
        deadline = time.time() + timeout
        while time.time() < deadline:
            with self._lock:
                if len(self.messages) >= count:
                    return True
            time.sleep(0.01)
        return False

    def shutdown(self) -> None:
        self._server.shutdown()
        self._thread.join(timeout=2.0)


def _wait_until(predicate, timeout: float = 2.0) -> bool:
    """Pompe la boucle d'evenements Qt (processEvents) le temps que les
    connexions "queued" cross-thread soient delivrees."""
    deadline = time.time() + timeout
    while time.time() < deadline:
        QCoreApplication.processEvents()
        if predicate():
            return True
        time.sleep(0.005)
    return False


# --- Commandes sortantes -----------------------------------------------------

def test_toutes_les_commandes_sortantes():
    collector = _RawCollector(9420)
    client = ArrangerOscClient("127.0.0.1", 9420, listen_port=9421)

    client.start()
    client.stop()
    client.select_intro("B")
    client.select_main("D")
    client.select_ending("C")
    client.request_break()
    client.set_tempo(132.0)
    client.select_style("Chicago12bar")
    client.toggle_instrument("guitar", False)
    client.set_instrument_volume("bass", 0.8)
    client.set_master_volume(0.9)
    client.set_chord_sustain(True)
    client.metronome_start()
    client.metronome_stop()
    client.set_metronome_tempo(60.0)
    client.set_metronome_meter(3)

    assert collector.wait_for_count(16)
    addresses = [m[0] for m in collector.messages]
    assert addresses == [
        "/arrangeur/start", "/arrangeur/stop",
        "/arrangeur/select_intro", "/arrangeur/select_main", "/arrangeur/select_ending",
        "/arrangeur/break",
        "/arrangeur/tempo", "/arrangeur/style/select", "/arrangeur/instrument/toggle",
        "/arrangeur/instrument/volume", "/arrangeur/master_volume", "/arrangeur/chord_sustain",
        "/arrangeur/metronome/start", "/arrangeur/metronome/stop",
        "/arrangeur/metronome/tempo", "/arrangeur/metronome/meter",
    ]

    select_intro_args = collector.messages[2][1]
    assert select_intro_args == ("B",)
    select_main_args = collector.messages[3][1]
    assert select_main_args == ("D",)
    select_ending_args = collector.messages[4][1]
    assert select_ending_args == ("C",)
    tempo_args = collector.messages[6][1]
    assert tempo_args == (132.0,)
    toggle_args = collector.messages[8][1]
    assert toggle_args == ("guitar", 0)
    volume_args = collector.messages[9][1]
    assert volume_args == ("bass", pytest.approx(0.8))
    master_volume_args = collector.messages[10][1]
    assert master_volume_args == (pytest.approx(0.9),)
    meter_args = collector.messages[15][1]
    assert meter_args == (3,)

    collector.shutdown()


# --- Réception : appel direct des handlers (sans réseau) ---------------------

def test_reception_directe_transport_state():
    client = ArrangerOscClient("127.0.0.1", 9422, listen_port=9423)
    received = []
    client.transport_state_changed.connect(received.append)

    client._on_transport_state("/arrangeur/status/transport_state", "main_a")

    assert received == ["main_a"]


def test_reception_directe_tempo():
    client = ArrangerOscClient("127.0.0.1", 9424, listen_port=9425)
    received = []
    client.tempo_changed.connect(received.append)

    client._on_tempo("/arrangeur/status/tempo", 132.0)

    assert received == [132.0]


def test_reception_directe_style_tempo():
    client = ArrangerOscClient("127.0.0.1", 9434, listen_port=9435)
    received = []
    client.style_tempo_changed.connect(received.append)
    tempo_received = []
    client.tempo_changed.connect(tempo_received.append)

    client._on_style_tempo("/arrangeur/status/style_tempo", 96.0)

    assert received == [96.0]
    assert tempo_received == [], "style_tempo ne doit pas passer par tempo_changed (metronome)"


def test_reception_directe_instrument():
    client = ArrangerOscClient("127.0.0.1", 9426, listen_port=9427)
    received = []
    client.instrument_changed.connect(lambda name, enabled: received.append((name, enabled)))

    client._on_instrument("/arrangeur/status/instrument", "piano", 0)

    assert received == [("piano", False)]


def test_reception_directe_beat():
    client = ArrangerOscClient("127.0.0.1", 9432, listen_port=9433)
    received = []
    client.beat_changed.connect(received.append)

    client._on_beat("/arrangeur/status/beat", 2)

    assert received == [2]


# --- Bout en bout : vrai reseau + thread + signal Qt -------------------------

def test_bout_en_bout_reception_chord():
    client = ArrangerOscClient("127.0.0.1", 9428, listen_port=9429)
    received = []
    client.chord_changed.connect(received.append)
    client.start_listening()

    sender = SimpleUDPClient("127.0.0.1", 9429)
    sender.send_message("/arrangeur/status/chord", "Dm7/G")

    assert _wait_until(lambda: len(received) >= 1)
    assert received == ["Dm7/G"]

    client.stop_listening()


def test_bout_en_bout_reception_style_tempo():
    client = ArrangerOscClient("127.0.0.1", 9436, listen_port=9437)
    received = []
    client.style_tempo_changed.connect(received.append)
    client.start_listening()

    SimpleUDPClient("127.0.0.1", 9437).send_message("/arrangeur/status/style_tempo", 118.0)

    assert _wait_until(lambda: len(received) >= 1)
    assert received == [118.0]

    client.stop_listening()


def test_bout_en_bout_plusieurs_messages():
    client = ArrangerOscClient("127.0.0.1", 9430, listen_port=9431)
    tempos = []
    states = []
    client.tempo_changed.connect(tempos.append)
    client.transport_state_changed.connect(states.append)
    client.start_listening()

    sender = SimpleUDPClient("127.0.0.1", 9431)
    sender.send_message("/arrangeur/status/tempo", 140.0)
    sender.send_message("/arrangeur/status/transport_state", "fill_aa")

    assert _wait_until(lambda: len(tempos) >= 1 and len(states) >= 1)
    assert tempos == [140.0]
    assert states == ["fill_aa"]

    client.stop_listening()
