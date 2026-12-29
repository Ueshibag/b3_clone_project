"""
tests/test_style_tempo_display.py

Le tempo par defaut d'un style, envoye par le moteur des sa selection
(/arrangeur/status/style_tempo), doit apparaitre dans l'afficheur TEMPO sans
attendre START -- et sans jamais toucher a l'afficheur du metronome.
"""
import os
import sys
from pathlib import Path

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "src"))

import pytest
from PySide6.QtWidgets import QApplication

from dashboard_ui.main_window import ArrangerWindow, MODE_ARRANGER, MODE_METRO_4_4


@pytest.fixture(scope="module")
def qapp():
    yield QApplication.instance() or QApplication(sys.argv)


def _displayed(window) -> int:
    """Valeur reellement affichee (caracteres des digits de l'afficheur)."""
    text = "".join(d._char for d in window.tempo_display._digits)
    return int(text)


def test_tempo_du_style_affiche_en_mode_arrangeur(qapp):
    window = ArrangerWindow(listen_port=9540)
    try:
        assert window.mode_group.current_index() == MODE_ARRANGER
        window._on_engine_style_tempo(96.0)
        assert window._arranger_tempo == 96
        assert _displayed(window) == 96
        window._on_engine_style_tempo(127.6)
        assert _displayed(window) == 128, "arrondi a l'entier le plus proche"
    finally:
        window.osc.stop_listening()


def test_signal_osc_style_tempo_met_a_jour_l_afficheur(qapp):
    window = ArrangerWindow(listen_port=9541)
    try:
        window.osc.style_tempo_changed.emit(104.0)
        assert _displayed(window) == 104
    finally:
        window.osc.stop_listening()


def test_mode_metronome_garde_son_propre_tempo(qapp):
    window = ArrangerWindow(listen_port=9542)
    try:
        window.mode_group._select(MODE_METRO_4_4)
        metro_before = _displayed(window)
        assert metro_before == window._metronome_tempo

        window._on_engine_style_tempo(150.0)
        assert _displayed(window) == metro_before, "l'afficheur du metronome ne doit pas bouger"
        assert window._metronome_tempo == metro_before

        window.mode_group._select(MODE_ARRANGER)
        assert _displayed(window) == 150, "retour en mode ARRANGER : tempo du style affiche"
    finally:
        window.osc.stop_listening()
