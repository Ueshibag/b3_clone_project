"""
tests/test_main_window_style_reset.py

Teste _reset_intro_ending_main_selection (appelee par _on_style_changed) --
bug reel trouve a l'usage : changer de style puis appuyer sur START sans
re-toucher Intro/Ending/Main ignorait silencieusement la selection
affichee, car le moteur reinitialise selected_intro_letter/
selected_ending_letter/selected_main_letter en interne a chaque
SelectStyleCommand (voir main.cpp) mais rien cote dashboard ne suivait ce
reset -- l'affichage restait bloque sur l'ancienne selection (ex. Intro
C) alors que le moteur, lui, etait deja revenu a 'A'.

Necessite un environnement graphique (ou QT_QPA_PLATFORM=offscreen) pour
instancier ArrangerWindow -- meme contrainte que le reste du dashboard,
voir README de ce dossier de tests si present.
"""
import os
import sys
from pathlib import Path
from unittest.mock import MagicMock

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "src"))

import pytest
from PySide6.QtWidgets import QApplication

from dashboard_ui.main_window import ArrangerWindow


@pytest.fixture(scope="module")
def qapp():
    app = QApplication.instance() or QApplication(sys.argv)
    yield app


def test_changement_de_style_reinitialise_intro_ending_main(qapp):
    # Port d'ecoute dedie, loin de tout autre fichier de test (voir
    # test_osc_client.py, ports 9420-9421) pour eviter toute collision --
    # ArrangerWindow demarre reellement un serveur OSC dans son
    # constructeur.
    window = ArrangerWindow(listen_port=9530)
    real_osc = window.osc  # garde une reference pour liberer le port a la fin
    try:
        # Simule l'etat "avant" : Intro cyclee jusqu'a C, MainC selectionne
        # -- exactement le scenario rapporte.
        window._intro_index = 2
        window.intro_display.set_text("C")
        window._ending_index = 1
        window.ending_display.set_text("B")
        for i, btn in enumerate(window.main_buttons):
            btn.set_active(i == 2)

        window.osc = MagicMock()
        window._on_style_changed(0)

        assert window._intro_index == 0
        assert window._ending_index == 0
        assert window.main_buttons[0].is_active() is True
        assert window.main_buttons[2].is_active() is False

        window.osc.select_intro.assert_called_once_with("A")
        window.osc.select_ending.assert_called_once_with("A")
        window.osc.select_main.assert_called_once_with("A")
    finally:
        real_osc.stop_listening()


def test_changement_de_famille_reinitialise_aussi(qapp):
    # _on_family_changed appelle _on_style_changed(0) en interne -- doit
    # beneficier du meme reset, pas seulement un changement de style pris
    # isolement. Port d'ecoute different du test precedent : stop_listening()
    # ne garantit pas la liberation synchrone du port (thread d'ecoute),
    # meme principe que test_osc_client.py (ports explicites par test).
    window = ArrangerWindow(listen_port=9531)
    real_osc = window.osc
    try:
        window._intro_index = 1
        for i, btn in enumerate(window.main_buttons):
            btn.set_active(i == 3)

        window.osc = MagicMock()
        if window._families:
            window._on_family_changed(0)

        assert window._intro_index == 0
        assert window.main_buttons[0].is_active() is True
    finally:
        real_osc.stop_listening()
