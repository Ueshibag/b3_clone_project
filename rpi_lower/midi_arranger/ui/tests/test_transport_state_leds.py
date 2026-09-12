"""
tests/test_transport_state_leds.py

Teste _on_engine_transport_state pour le scenario complet decrit par
l'utilisateur : LED fixe = section qui boucle (MAIN), LED clignotante =
section qui se joue une seule fois (FILL/INTRO/ENDING), verrouillage
Style/Famille pendant toute la duree de la lecture.
"""
import os
import sys
from pathlib import Path

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "src"))

import pytest
from PySide6.QtWidgets import QApplication

from dashboard_ui.main_window import ArrangerWindow


@pytest.fixture(scope="module")
def qapp():
    yield QApplication.instance() or QApplication(sys.argv)


def _leds(window):
    return {
        "family_enabled": window.family_nav.isEnabled(),
        "main_active": [b.is_active() for b in window.main_buttons],
        "main_blink": [b.is_blinking() for b in window.main_buttons],
        "intro": (window.intro_btn.is_active(), window.intro_btn.is_blinking()),
        "ending": (window.ending_btn.is_active(), window.ending_btn.is_blinking()),
    }


def test_scenario_complet_intro_fill_main_ending(qapp):
    window = ArrangerWindow(listen_port=9532)
    real_osc = window.osc
    try:
        window._on_engine_transport_state("introB")
        s = _leds(window)
        assert s["family_enabled"] is False, "Intro qui joue doit verrouiller Style/Famille"
        assert s["intro"] == (False, True), "Intro clignote pendant qu'elle joue"
        assert s["ending"] == (False, False)
        assert not any(s["main_active"]) and not any(s["main_blink"])

        window._on_engine_transport_state("mainA")
        s = _leds(window)
        assert s["main_active"] == [True, False, False, False]
        assert not any(s["main_blink"])
        assert s["intro"] == (False, False), "Intro doit s'eteindre une fois le Main demarre"
        assert s["family_enabled"] is False, "Toujours verrouille : l'arrangeur joue toujours"

        window._on_main_selected(1)  # clic reel sur MAIN B -- met a jour _last_requested_main_letter
        window._on_engine_transport_state("fillAB")
        s = _leds(window)
        assert not any(s["main_active"]), "Plus aucun Main actif pendant un Fill"
        assert s["main_blink"] == [False, True, False, False], "Le Main CIBLE (B) clignote"

        window._on_engine_transport_state("mainB")
        s = _leds(window)
        assert s["main_active"] == [False, True, False, False]
        assert not any(s["main_blink"])

        window._on_engine_transport_state("endingC")
        s = _leds(window)
        assert not any(s["main_active"]), "Le Main precedent s'eteint quand Ending demarre reellement"
        assert s["ending"] == (False, True)

        window._on_engine_transport_state("")
        s = _leds(window)
        assert s["family_enabled"] is True, "Arret complet : Style/Famille redeviennent selectionnables"
        # Voir decision utilisateur : apres la fin d'un ENDING (precisement
        # ce scenario), MAIN A redevient la selection affichee pour le
        # prochain demarrage -- pas "rien d'actif".
        assert s["main_active"] == [True, False, False, False]
        assert not any(s["main_blink"])
        assert s["intro"] == (False, False)
        assert s["ending"] == (False, False)
    finally:
        real_osc.stop_listening()


def test_fill_sur_place_fait_clignoter_le_meme_bouton(qapp):
    # Cas explicitement confirme par l'utilisateur : reappuyer sur le MAIN
    # deja actif (fillXX) doit aussi faire clignoter CE bouton, pas le
    # laisser fixe.
    window = ArrangerWindow(listen_port=9533)
    real_osc = window.osc
    try:
        window._on_engine_transport_state("mainA")
        assert window.main_buttons[0].is_active() is True

        window._on_main_selected(0)  # re-clic reel sur MAIN A (deja actif) -- fill sur place
        window._on_engine_transport_state("fillAA")
        assert window.main_buttons[0].is_active() is False
        assert window.main_buttons[0].is_blinking() is True
    finally:
        real_osc.stop_listening()


def test_pas_dintro_ni_ending_dans_le_style_led_reste_eteinte(qapp):
    # Si le style n'a pas d'Intro/Ending, le moteur ne joue jamais de
    # section "introX"/"endingX" -- les LED correspondantes ne doivent
    # jamais s'allumer, meme en clignotant, puisque cet evenement n'arrive
    # simplement jamais. On verifie juste l'etat par defaut (jamais touche).
    window = ArrangerWindow(listen_port=9534)
    real_osc = window.osc
    try:
        window._on_engine_transport_state("mainA")
        assert window.intro_btn.is_blinking() is False
        assert window.ending_btn.is_blinking() is False
    finally:
        real_osc.stop_listening()


def test_repli_sur_fill_sur_place_clignote_quand_meme_la_vraie_cible_demandee(qapp):
    # Reproduit exactement le bug rapporte sur materiel : l'utilisateur
    # demande MAIN B alors que MAIN A joue, mais le style n'a pas de
    # "fillAB" dedie (cas reel confirme sur BarryDisco -- seule fillBA
    # existe) -- le moteur retombe alors sur "fillAA" (sur place, voir
    # find_transition_fill). Le dashboard doit quand meme faire clignoter
    # B (la vraie demande), pas A (la derniere lettre du nom de la
    # section REELLEMENT jouee, trompeuse dans ce cas precis).
    window = ArrangerWindow(listen_port=9535)
    real_osc = window.osc
    try:
        window._on_engine_transport_state("mainA")
        window._on_main_selected(1)  # l'utilisateur demande MAIN B
        window._on_engine_transport_state("fillAA")  # le moteur retombe sur le repli

        assert window.main_buttons[1].is_blinking() is True, \
            "B (la cible reellement demandee) doit clignoter, pas A"
        assert window.main_buttons[0].is_blinking() is False
    finally:
        real_osc.stop_listening()


def test_arret_sans_ending_ne_force_pas_main_a(qapp):
    # Contre-exemple du scenario precedent : un arret qui ne fait PAS
    # suite a un Ending (ex. le style n'en a pas, repli moteur direct) ne
    # doit pas selectionner MAIN A -- seul un Ending qui vient de se
    # terminer declenche ce comportement (voir decision utilisateur).
    window = ArrangerWindow(listen_port=9536)
    real_osc = window.osc
    try:
        window._on_engine_transport_state("mainC")
        assert window.main_buttons[2].is_active() is True

        window._on_engine_transport_state("")  # arret direct, jamais passe par un Ending
        assert not any(b.is_active() for b in window.main_buttons), \
            "Sans Ending prealable, aucun Main ne doit etre force actif"
    finally:
        real_osc.stop_listening()
