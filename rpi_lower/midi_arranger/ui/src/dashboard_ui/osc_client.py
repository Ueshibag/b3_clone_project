"""
dashboard_ui/osc_client.py

Client OSC vers le moteur d'arrangeur (RPi5 #1) : envoie les commandes
utilisateur, écoute les messages de statut renvoyés en retour. Adresses
exactement symétriques à celles définies côté moteur (voir
engine/libs/osc_control/include/osc_control/osc_command.hpp et
osc_status_sender.hpp).

Les messages de statut arrivent sur un thread réseau dédié (pas le thread Qt
principal) : ArrangerOscClient est un QObject et expose des Signal Qt plutôt
que de simples callbacks Python -- Qt marshalle automatiquement l'appel vers
le thread du récepteur (connexion "queued" automatique), donc le GUI peut se
connecter à ces signaux sans se soucier du threading.
"""

from __future__ import annotations

import inspect
import logging
import threading
from typing import Optional

from PySide6.QtCore import QObject, Signal
from pythonosc.dispatcher import Dispatcher
from pythonosc.osc_server import ThreadingOSCUDPServer
from pythonosc.udp_client import SimpleUDPClient

logger = logging.getLogger("dashboard_ui")


class ArrangerOscClient(QObject):
    """
    `host`/`port` : adresse du moteur (RPi5 #1) pour l'envoi des commandes.
    `listen_port` : port local sur lequel ce client écoute les messages de
    statut renvoyés par le moteur (voir OscStatusSender côté C++, configuré
    pour cibler ce même port).
    """

    transport_state_changed = Signal(str)
    chord_changed = Signal(str)
    tempo_changed = Signal(float)
    # Tempo de l'arrangeur hors lecture (tempo par defaut du style apres une
    # selection de style) -- adresse distincte de /status/tempo pour ne jamais
    # toucher a l'afficheur du metronome, voir ArrangerWindow._on_engine_style_tempo.
    style_tempo_changed = Signal(float)
    instrument_changed = Signal(str, bool)
    beat_changed = Signal(int)
    # Ordre d'arret du Pi lower, emis uniquement quand il vient du Pi upper
    # (bouton SHUTDOWN du GUI upper) -- voir _on_system_shutdown.
    shutdown_requested = Signal()

    def __init__(self, host: str, port: int, listen_port: int = 9001,
                 parent: Optional[QObject] = None) -> None:
        super().__init__(parent)
        self._client = SimpleUDPClient(host, port)
        # Seul le Pi upper (adresse du moteur) peut ordonner l'arret.
        self._shutdown_sender_ips = {host, "127.0.0.1"}

        self._dispatcher = Dispatcher()
        self._dispatcher.map("/arrangeur/status/transport_state", self._on_transport_state)
        self._dispatcher.map("/arrangeur/status/chord", self._on_chord)
        self._dispatcher.map("/arrangeur/status/tempo", self._on_tempo)
        self._dispatcher.map("/arrangeur/status/style_tempo", self._on_style_tempo)
        self._dispatcher.map("/arrangeur/status/instrument", self._on_instrument)
        self._dispatcher.map("/arrangeur/status/beat", self._on_beat)
        self._map_system_shutdown()

        self._server = ThreadingOSCUDPServer(("0.0.0.0", listen_port), self._dispatcher)
        self._server_thread: Optional[threading.Thread] = None

    def _map_system_shutdown(self) -> None:
        """Associe /system/shutdown avec filtrage sur l'IP de l'expediteur
        (python-osc >= 1.8 : needs_reply_address). Sur une version plus
        ancienne, on retombe sur un handler sans filtrage IP : seul le jeton
        du message protege alors contre un envoi accidentel."""
        try:
            accepts = "needs_reply_address" in inspect.signature(self._dispatcher.map).parameters
        except (TypeError, ValueError):
            accepts = False
        if accepts:
            self._dispatcher.map("/system/shutdown", self._on_system_shutdown_from,
                                 needs_reply_address=True)
        else:
            logger.warning("python-osc sans needs_reply_address : /system/shutdown "
                           "accepte sans filtrage d'adresse IP")
            self._dispatcher.map("/system/shutdown", self._on_system_shutdown_anon)

    def start_listening(self) -> None:
        """Démarre l'écoute des messages de statut sur un thread dédié --
        à appeler une fois, après avoir connecté les signaux on_xxx du GUI."""
        if self._server_thread is not None:
            return
        self._server_thread = threading.Thread(target=self._server.serve_forever, daemon=True)
        self._server_thread.start()
        logger.info("Client OSC en écoute sur le port %d", self._server.server_address[1])

    def stop_listening(self) -> None:
        if self._server_thread is None:
            return
        self._server.shutdown()
        self._server_thread.join(timeout=2.0)
        self._server_thread = None

    def listen_port(self) -> int:
        return self._server.server_address[1]

    # --- Réception (appelés sur le thread du serveur OSC) -------------------

    def _on_transport_state(self, address: str, pattern_id: str) -> None:
        self.transport_state_changed.emit(pattern_id)

    def _on_chord(self, address: str, chord_symbol: str) -> None:
        self.chord_changed.emit(chord_symbol)

    def _on_tempo(self, address: str, bpm) -> None:
        self.tempo_changed.emit(float(bpm))

    def _on_style_tempo(self, address: str, bpm) -> None:
        self.style_tempo_changed.emit(float(bpm))

    def _on_instrument(self, address: str, name: str, enabled) -> None:
        self.instrument_changed.emit(name, bool(enabled))

    def _on_beat(self, address: str, beat_index) -> None:
        self.beat_changed.emit(int(beat_index))

    SHUTDOWN_TOKEN = "b3-shutdown"

    def _on_system_shutdown_from(self, client_address, address: str, *args) -> None:
        ip = client_address[0]
        if ip not in self._shutdown_sender_ips:
            logger.warning("/system/shutdown ignore : expediteur %s non autorise", ip)
            return
        self._on_system_shutdown_anon(address, *args)

    def _on_system_shutdown_anon(self, address: str, *args) -> None:
        if not args or args[0] != self.SHUTDOWN_TOKEN:
            logger.warning("/system/shutdown ignore : jeton absent ou incorrect")
            return
        logger.info("Ordre d'arret recu du Pi upper")
        self.shutdown_requested.emit()

    # --- Commandes envoyées au moteur ---------------------------------------

    def start(self) -> None:
        self._client.send_message("/arrangeur/start", [])

    def stop(self) -> None:
        self._client.send_message("/arrangeur/stop", [])

    def select_intro(self, letter: str) -> None:
        self._client.send_message("/arrangeur/select_intro", letter)

    def select_main(self, letter: str) -> None:
        self._client.send_message("/arrangeur/select_main", letter)

    def select_ending(self, letter: str) -> None:
        self._client.send_message("/arrangeur/select_ending", letter)

    def request_break(self) -> None:
        self._client.send_message("/arrangeur/break", [])

    def set_tempo(self, bpm: float) -> None:
        self._client.send_message("/arrangeur/tempo", float(bpm))

    def select_style(self, style_id: str) -> None:
        self._client.send_message("/arrangeur/style/select", style_id)

    def toggle_instrument(self, name: str, enabled: bool) -> None:
        self._client.send_message("/arrangeur/instrument/toggle", [name, 1 if enabled else 0])

    def set_instrument_volume(self, name: str, volume: float) -> None:
        """volume : 0.0-1.0 (voir PatternSequencer::set_instrument_volume)."""
        self._client.send_message("/arrangeur/instrument/volume", [name, float(volume)])

    def set_master_volume(self, volume: float) -> None:
        """volume : 0.0-1.0 (voir PatternSequencer::set_master_volume) -- se
        combine multiplicativement avec le volume de chaque instrument."""
        self._client.send_message("/arrangeur/master_volume", float(volume))

    def set_chord_sustain(self, enabled: bool) -> None:
        self._client.send_message("/arrangeur/chord_sustain", 1 if enabled else 0)

    def metronome_start(self) -> None:
        self._client.send_message("/arrangeur/metronome/start", [])

    def metronome_stop(self) -> None:
        self._client.send_message("/arrangeur/metronome/stop", [])

    def set_metronome_tempo(self, bpm: float) -> None:
        self._client.send_message("/arrangeur/metronome/tempo", float(bpm))

    def set_metronome_meter(self, beats_per_bar: int) -> None:
        """beats_per_bar : 3 ou 4 (voir SetMetronomeMeterCommand côté moteur)."""
        self._client.send_message("/arrangeur/metronome/meter", int(beats_per_bar))
