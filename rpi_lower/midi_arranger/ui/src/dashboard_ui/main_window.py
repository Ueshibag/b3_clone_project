"""
dashboard_ui/main_window.py

Fenêtre principale du dashboard Rythme/Arrangeur (RPi5 #2, écran 7").

Règle transversale de ce fichier : TOUS les boutons du GUI partagent la
même hauteur (CONTROL_HEIGHT), pour une cohérence tactile et visuelle sur
tout l'écran -- voir décision utilisateur.

Deux pages (QStackedWidget), navigation par swipe plein écran (voir
vintage/swipe_navigator.py) -- écran 7" trop petit pour à la fois des
widgets de changement de page ET des boutons larges, voir décision
utilisateur :
  - Page 1 : RYTHME - TEMPO (transport, tempo, LEDs, section en cours),
    STYLE (famille/style), INSTRUMENTS (activer/désactiver chaque groupe).
  - Page 2 : METRONOME (sélection du mode), ARRANGER (accord figé),
    VOLUME (réglage fin par groupe + volume général).

Le câblage OSC réel (envoi des commandes vers le moteur) est laissé en
callbacks explicites (_on_xxx) pour l'instant -- ce fichier se concentre sur
la validation visuelle du layout ; le branchement OSC est l'étape suivante.
"""

from __future__ import annotations

import json
import logging
import os
import re
import subprocess
import threading
from pathlib import Path
from typing import Optional

from PySide6.QtCore import Qt, QTimer
from PySide6.QtWidgets import (
    QWidget, QVBoxLayout, QHBoxLayout, QGridLayout, QLabel, QStackedWidget,
    QSpacerItem, QSizePolicy,
)

from .vintage.theme import sc, vintage_font, PAL
from .vintage.common_widgets import PlateTitle, RoundedIvoryFrame, AnthraciteBackground
from .vintage.seven_segment import SevenSegmentDisplay
from .vintage.dot_matrix import DotMatrixDisplay
from .vintage.nav_display import NavigableDisplay
from .vintage.control_buttons import GlyphButton, LabelButton, ButtonGroup
from .vintage.rect_led_button import RectLedButton
from .vintage.led_indicator import BeatLedRow
from .vintage.linear_slider import LinearSlider
from .vintage.swipe_navigator import SwipeNavigator
from .osc_client import ArrangerOscClient
from .overlays import (
    ScreenOverlay, WELCOME_IMAGE, SHUTTING_DOWN_IMAGE, BYE_IMAGE, SCREEN_DURATION_MS,
)

logger = logging.getLogger("dashboard_ui")

# Hauteur commune a TOUS les boutons du GUI (voir docstring du module),
# sauf START/STOP qui couvrent exceptionnellement 2 lignes de la grille
# (METRO 4/4 + ARRANGER) -- voir decision utilisateur.
CONTROL_HEIGHT = 64
GRID_V_SPACING = 10
TRANSPORT_HEIGHT = CONTROL_HEIGHT * 2 + GRID_V_SPACING

# Proportions de l'afficheur 7-segments -- identiques partout (tempo comme
# style), voir décision utilisateur ("dessine tes afficheurs de tempo comme
# ceux de style").
DIGIT_MIN_SIZE = (28, 52)
DIGIT_MARGINS = (8, 6, 8, 6)
DIGIT_SPACING = 3

# Catalogue de styles : chargé depuis styles_catalog.json (généré par
# scripts/generate_styles_catalog.py à partir des vrais style.json -- voir
# ce script pour le format exact). Les deux Raspberry Pi n'ayant pas de
# disque partagé, ce fichier est la façon dont la liste réelle des
# familles/styles/instruments est transmise au dashboard.
_CATALOG_PATH = Path(__file__).resolve().parent / "styles_catalog.json"


def load_style_catalog() -> dict[str, list[tuple[str, str, list[tuple[str, list[str]]]]]]:
    """Charge styles_catalog.json s'il existe ; sinon retombe sur un
    catalogue vide avec un avertissement (jamais un plantage -- le dashboard
    doit rester utilisable même si le catalogue n'a pas encore été généré
    ou déployé).

    Chaque style expose une liste de GROUPES (pas d'instruments bruts) --
    (libellé affiché, [noms d'instruments réels du groupe]) -- pour que le
    dashboard n'affiche jamais plus de 3 boutons (DRUMS/BASS/OTHERS) quelle
    que soit la richesse réelle de l'accompagnement (voir
    scripts/generate_styles_catalog.py et decisions.md)."""
    if not _CATALOG_PATH.exists():
        logger.warning(
            "Catalogue de styles introuvable (%s). Lancer "
            "scripts/generate_styles_catalog.py puis redéployer dashboard_ui/. "
            "Démarrage avec un catalogue vide.", _CATALOG_PATH,
        )
        return {}
    try:
        data = json.loads(_CATALOG_PATH.read_text(encoding="utf-8"))
    except json.JSONDecodeError as e:
        logger.error("Catalogue de styles invalide (%s): %s -- catalogue vide.", _CATALOG_PATH, e)
        return {}

    result: dict[str, list[tuple[str, str, list[tuple[str, list[str]]]]]] = {}
    for family, styles in data.get("families", {}).items():
        result[family] = [
            (s["id"], s["name"], [(g["group"], g["instruments"]) for g in s["instrument_groups"]])
            for s in styles
        ]
    return result

TEMPO_MIN, TEMPO_MAX = 40, 240
METRONOME_TEMPO_MIN, METRONOME_TEMPO_MAX = 10, 160

# Index du ButtonGroup mode : 0=Metro 3/4, 1=Metro 4/4, 2=Arrangeur.
MODE_METRO_3_4, MODE_METRO_4_4, MODE_ARRANGER = 0, 1, 2


_SECTION_NAME_RE = re.compile(r"^(main|fill|intro|ending)([A-Z]*)$")


def _make_seven_segment(digits: int) -> SevenSegmentDisplay:
    return SevenSegmentDisplay(
        digits=digits,
        digit_min_size=(sc(DIGIT_MIN_SIZE[0]), sc(DIGIT_MIN_SIZE[1])),
        margins=tuple(sc(m) for m in DIGIT_MARGINS),
        spacing=sc(DIGIT_SPACING),
    )


# La matrice a points est visuellement plus dense (35 points/caractere) que
# le 7-segments -- cellule legerement plus etroite pour un rendu equilibre
# a cote de lui, meme hauteur (DIGIT_MIN_SIZE[1]) pour rester aligne.
DOT_CELL_SIZE = (24, DIGIT_MIN_SIZE[1])


def _transport_button_size() -> tuple[int, int]:
    """Largeur/hauteur (pixels reels, deja mis a l'echelle) des boutons
    START/STOP/FILL -- hauteur sur 2 lignes de grille (METRO 4/4 +
    ARRANGER, historiquement) + l'espacement entre les deux. Extrait en
    fonction partagee pour garantir des dimensions RIGOUREUSEMENT
    identiques (pas juste "a peu pres pareil") aux boutons DRUMS/BASS/
    OTHERS du panneau INSTRUMENTS -- voir _InstrumentToggleRow, decision
    utilisateur."""
    width = 190
    height = 2 * sc(CONTROL_HEIGHT) + sc(GRID_V_SPACING)
    return width, height




def _make_dot_matrix(chars: int, glyph_mode: str = "chord") -> DotMatrixDisplay:
    return DotMatrixDisplay(
        chars=chars,
        cell_size=(sc(DOT_CELL_SIZE[0]), sc(DOT_CELL_SIZE[1])),
        margins=tuple(sc(m) for m in DIGIT_MARGINS),
        spacing=sc(DIGIT_SPACING),
        glyph_mode=glyph_mode,
    )


class _InstrumentToggleRow(QWidget):
    """Une unite du panneau ARRANGER (page 2) : bouton bascule activer/
    desactiver avec LED rectangulaire integree (RectLedButton) -- memes
    dimensions que MAIN A-D/START/STOP (voir _transport_button_size,
    decision utilisateur). Le reglage de volume associe au meme groupe vit
    separement dans _InstrumentVolumeRow (panneau VOLUME, page 2).

    RectLedButton.set_active() pilote a la fois l'aspect enfonce ET la LED
    integree en un seul appel -- reflete l'etat COURANT du bouton (actif =
    enfonce/LED allumee), pas un flash momentane.

    Represente un GROUPE (ex. "OTHERS" = guitare+piano+cordes), pas un seul
    instrument -- toute action sur ce widget envoie une commande OSC
    distincte par instrument reel du groupe (voir _rebuild_instrument_rows
    et decisions.md : le dashboard n'affiche jamais plus de 3 boutons)."""

    def __init__(self, group_label: str, instruments: list[str], osc_client,
                 parent: Optional[QWidget] = None) -> None:
        super().__init__(parent)
        self.group_label = group_label
        self._instruments = instruments  # noms reels (minuscules), pour l'OSC
        self._osc = osc_client
        self._enabled = True

        layout = QVBoxLayout(self)
        layout.setContentsMargins(0, 0, 0, 0)

        transport_w, transport_h = _transport_button_size()
        self.toggle_btn = RectLedButton(group_label, led_color="green",
                                         size=(transport_w, CONTROL_HEIGHT), font_size=19)
        self.toggle_btn.setFixedHeight(transport_h)
        self.toggle_btn.set_active(True)  # actif par defaut -- LED integree synchronisee des le depart
        self.toggle_btn.clicked.connect(self._on_toggle_clicked)
        layout.addWidget(self.toggle_btn)

    def _on_toggle_clicked(self) -> None:
        self._enabled = not self._enabled
        self.toggle_btn.set_active(self._enabled)  # pilote deja l'aspect ET la LED integree
        for name in self._instruments:
            self._osc.toggle_instrument(name.lower(), self._enabled)


class _InstrumentVolumeRow(QWidget):
    """Une ligne du panneau VOLUME (page 2) : label (identifie le groupe,
    non cliquable -- l'activation/désactivation vit dans
    _InstrumentToggleRow, panneau INSTRUMENTS de la page 1) + affichage
    7-segments de la valeur + boutons +/-. Voir _InstrumentToggleRow pour le
    principe de groupe (jamais un seul instrument brut)."""

    def __init__(self, group_label: str, instruments: list[str], osc_client,
                 initial_volume: int = 80, parent: Optional[QWidget] = None) -> None:
        super().__init__(parent)
        self.group_label = group_label
        self._instruments = instruments  # noms reels (minuscules), pour l'OSC
        self._osc = osc_client
        self._volume = initial_volume

        layout = QHBoxLayout(self)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.setSpacing(sc(6))

        label = QLabel(group_label)
        label.setFont(vintage_font(sc(13)))
        label.setStyleSheet(f"color: {PAL.CREAM.name()};")
        label.setFixedWidth(sc(150))

        # Largeur augmentee (hauteur inchangee, CONTROL_HEIGHT) -- voir
        # decision utilisateur. GlyphButton.setFixedSize() verrouille
        # correctement les deux dimensions independamment (pas le meme
        # piege que LinearSlider/SevenSegmentDisplay, qui n'utilisaient que
        # setFixedHeight -- voir historique).
        MINUS_PLUS_WIDTH = 90
        self.minus_btn = GlyphButton("minus", size=(MINUS_PLUS_WIDTH, CONTROL_HEIGHT))
        self.display = _make_seven_segment(3)
        self.plus_btn = GlyphButton("plus", size=(MINUS_PLUS_WIDTH, CONTROL_HEIGHT))

        self.minus_btn.clicked.connect(self._on_minus)
        self.plus_btn.clicked.connect(self._on_plus)

        layout.addWidget(label)
        layout.addStretch(1)
        layout.addWidget(self.minus_btn)
        layout.addWidget(self.display)
        layout.addWidget(self.plus_btn)

        self._refresh()

    def _refresh(self) -> None:
        self.display.set_value(self._volume)

    def _on_minus(self) -> None:
        self._volume = max(0, self._volume - 5)
        self._refresh()
        for name in self._instruments:
            self._osc.set_instrument_volume(name.lower(), self._volume / 100.0)

    def _on_plus(self) -> None:
        self._volume = min(100, self._volume + 5)
        self._refresh()
        for name in self._instruments:
            self._osc.set_instrument_volume(name.lower(), self._volume / 100.0)


class ArrangerWindow(QWidget):
    def __init__(self, engine_host: str = "127.0.0.1", engine_port: int = 9000,
                 listen_port: int = 9001, parent: Optional[QWidget] = None) -> None:
        super().__init__(parent)
        self.setWindowTitle("Rythme & Arrangeur")

        self.osc = ArrangerOscClient(engine_host, engine_port, listen_port=listen_port, parent=self)
        self.osc.transport_state_changed.connect(self._on_engine_transport_state)
        self.osc.tempo_changed.connect(self._on_engine_tempo)
        self.osc.style_tempo_changed.connect(self._on_engine_style_tempo)
        self.osc.beat_changed.connect(self.set_current_beat)
        self.osc.shutdown_requested.connect(self._on_shutdown_requested)

        # Catalogue reel (voir load_style_catalog) -- vide si le fichier n'a
        # pas encore ete genere/deploye, gere sans planter (voir ci-dessus).
        self._catalog = load_style_catalog()
        self._families = list(self._catalog.keys())
        self._metronome_tempo = 60
        self._arranger_tempo = 132
        self._current_beat = 0
        self._instrument_toggle_rows: list[_InstrumentToggleRow] = []
        self._instrument_volume_rows: list[_InstrumentVolumeRow] = []

        background = AnthraciteBackground(self)
        outer = QVBoxLayout(self)
        outer.setContentsMargins(0, 0, 0, 0)
        outer.addWidget(background)

        content = QVBoxLayout(background)
        content.setContentsMargins(sc(20), sc(10), sc(20), sc(10))
        content.setSpacing(sc(10))

        self._stacked = QStackedWidget()
        self._stacked.addWidget(self._build_page1())
        self._stacked.addWidget(self._build_page2())
        content.addWidget(self._stacked)

        # Swipe n'importe ou sur l'ecran (pas de fleches/onglets -- l'ecran
        # 7" est trop petit pour se permettre des widgets de navigation en
        # plus des boutons larges, voir decision utilisateur). Installe sur
        # `self` (widget racine) : actif sur toute la fenetre, widgets
        # enfants compris -- voir vintage/swipe_navigator.py, valide au
        # prealable dans un prototype isole (swipe_poc.py).
        self._swipe_navigator = SwipeNavigator(self._stacked)
        self.installEventFilter(self._swipe_navigator)

        # TEMPO et STYLE (page 1, rangee du haut) doivent avoir EXACTEMENT la
        # meme hauteur (voir gui_spec.txt : "ils ont la meme hauteur") -- on
        # prend le plus grand des deux besoins naturels et on l'applique aux
        # deux cadres. Meme principe pour ARRANGER et VOLUME (page 2, deja
        # en place, inchange).
        common_height_p1 = max(self._tempo_frame.sizeHint().height(), self._style_frame.sizeHint().height())
        self._tempo_frame.setFixedHeight(common_height_p1)
        self._style_frame.setFixedHeight(common_height_p1)

        common_height_p2 = max(self._volume_panel_max_height, self._page2_arranger_frame.sizeHint().height())
        self._page2_arranger_frame.setFixedHeight(common_height_p2)
        self._volume_frame.setFixedHeight(common_height_p2)

        self._on_family_changed(0)  # peuple le sélecteur de style + les instruments
        self._refresh_tempo_display()
        self.chord_display.set_text("")  # rien tant qu'aucun accord detecte

        self.osc.chord_changed.connect(self.chord_display.set_text)
        self.osc.start_listening()

        # Ecran Welcome (meme image que le Pi upper). Cree EN DERNIER pour
        # etre au-dessus de tout le reste ; affiche des maintenant (pas de
        # flash de l'interface), la minuterie de 3 s ne demarre qu'au premier
        # showEvent -- voir showEvent. Redimensionne dans resizeEvent.
        self._overlay = ScreenOverlay(self)
        self._overlay.show_image(WELCOME_IMAGE)
        self._welcome_timer_started = False

    def _on_shutdown_requested(self) -> None:
        """Le Pi upper a demande l'extinction (son bouton SHUTDOWN) : meme
        sequence que sur l'upper -- "Shutting down" 3 s, "Bye" 3 s -- puis
        extinction de ce Pi. Appele sur le thread Qt (signal) ; la commande
        shutdown tourne dans un thread a part pour ne pas figer l'affichage."""
        if getattr(self, "_shutdown_started", False):
            return
        self._shutdown_started = True
        logger.info("Arret du Pi lower demande par le Pi upper")

        # Une eventuelle minuterie Welcome encore en cours ne doit pas
        # cacher l'ecran de fin.
        self._welcome_timer_started = True
        self._overlay.show_for(SHUTTING_DOWN_IMAGE, SCREEN_DURATION_MS, then=self._show_bye_screen)

    def _show_bye_screen(self) -> None:
        self._overlay.show_for(BYE_IMAGE, SCREEN_DURATION_MS, then=self._run_system_shutdown)

    def _run_system_shutdown(self) -> None:
        def _run() -> None:
            logging.shutdown()   # vide les handlers avant l'extinction
            os.sync()
            rc = subprocess.run(["sudo", "-n", "shutdown", "-h", "now"], check=False).returncode
            if rc != 0:
                logger.error("shutdown a echoue (code %d) -- verifier sudoers", rc)
                self._shutdown_started = False

        threading.Thread(target=_run, daemon=True).start()

    def _hide_welcome_screen(self) -> None:
        # Ne cache pas l'overlay si la sequence d'arret a pris le relais.
        if not getattr(self, "_shutdown_started", False):
            self._overlay.hide()

    def resizeEvent(self, event) -> None:  # noqa: N802 (override Qt)
        super().resizeEvent(event)
        # showFullScreen() redimensionne la fenetre apres coup : l'overlay
        # doit suivre, sinon il ne couvre pas tout l'ecran.
        if getattr(self, "_overlay", None) is not None:
            self._overlay.fit_to_parent()

    def closeEvent(self, event) -> None:  # noqa: N802 (override Qt)
        self.osc.stop_listening()
        super().closeEvent(event)

    def showEvent(self, event) -> None:  # noqa: N802 (override Qt)
        super().showEvent(event)
        # Ne peut se faire qu'ICI, pas dans __init__ : main.py redimensionne
        # la fenetre (resize()/showFullScreen()) APRES la construction de
        # ArrangerWindow -- mesurer plus tot donnerait la geometrie
        # provisoire d'un panneau pas encore a sa taille finale. Idempotent
        # (mesure reelle a chaque appel, pas une valeur accumulee) : sans
        # risque a rappeler plusieurs fois si la fenetre est montree/cachee/
        # remontree.
        self._center_volume_rows()
        self._align_style_rows_with_tempo()
        if not self._welcome_timer_started:
            self._welcome_timer_started = True
            QTimer.singleShot(SCREEN_DURATION_MS, self._hide_welcome_screen)

    def _align_style_rows_with_tempo(self) -> None:
        """Ajuste self._style_top_spacer/_style_mid_spacer pour que le
        centre de family_nav tombe exactement sur le centre de la rangee de
        LEDs du panneau TEMPO, et le centre de style_nav sur le centre de la
        rangee de controle du tempo (-/afficheur/+) -- TEMPO sert de
        REFERENCE, jamais modifie (voir decision utilisateur). Idempotent,
        meme technique de mesure/correction que _center_volume_rows :
        mesure reelle a chaque appel, sans risque a rappeler plusieurs fois."""
        self._style_layout.activate()

        def center_y(widget: QWidget) -> int:
            return widget.mapTo(self, widget.rect().center()).y()

        tempo_leds_center = center_y(self.beat_leds)
        tempo_controls_center = center_y(self.tempo_display)
        family_center = center_y(self.family_nav)
        style_center = center_y(self.style_nav)

        # Decalage a appliquer a chaque espaceur pour atteindre les cibles.
        # style_nav depend de top_spacer ET mid_spacer (l'un derriere
        # l'autre) : deplacer top_spacer deplace aussi style_nav d'autant,
        # donc mid_spacer doit compenser ce deplacement en plus de son
        # propre ecart pour atteindre sa cible independamment.
        delta_family = tempo_leds_center - family_center
        delta_style = tempo_controls_center - style_center

        top_h = max(0, self._style_top_spacer.sizeHint().height() + delta_family)
        mid_h = max(0, self._style_mid_spacer.sizeHint().height() + delta_style - delta_family)

        self._style_top_spacer.changeSize(0, top_h, QSizePolicy.Policy.Minimum, QSizePolicy.Policy.Fixed)
        self._style_mid_spacer.changeSize(0, mid_h, QSizePolicy.Policy.Minimum, QSizePolicy.Policy.Fixed)
        self._style_layout.invalidate()
        self._style_layout.activate()

    def _center_volume_rows(self) -> None:
        """Ajuste self._volume_top_spacer/_volume_bottom_spacer pour que le
        bloc de lignes du panneau VOLUME (afficheurs 7-segments + boutons
        -/+, qui restent proches des afficheurs puisqu'ils vivent dans la
        meme ligne) soit exactement centre entre le bas du titre VOLUME et
        le haut du potentiometre MASTER -- meme technique de mesure/
        correction que _center_section_display_on_tempo (voir ce
        commentaire pour le pourquoi : un partage a poids de stretch egaux
        ne suffisait pas a garantir une symetrie VISUELLE, a cause d'un
        espace fixe qui existait avant MASTER)."""
        self._volume_outer_layout.activate()
        title = self._volume_frame.findChild(PlateTitle)
        title_bottom = title.mapTo(self, title.rect().bottomLeft()).y()
        rows_top = self._instrument_volume_rows[0].mapTo(
            self, self._instrument_volume_rows[0].rect().topLeft()).y()
        rows_bottom = self._instrument_volume_rows[-1].mapTo(
            self, self._instrument_volume_rows[-1].rect().bottomLeft()).y()
        master_top = self.master_volume.mapTo(self, self.master_volume.rect().topLeft()).y()

        available = master_top - title_bottom
        rows_height = rows_bottom - rows_top
        each_side = max(0, (available - rows_height) // 2)

        self._volume_top_spacer.changeSize(
            1, each_side, QSizePolicy.Policy.Minimum, QSizePolicy.Policy.Fixed)
        self._volume_bottom_spacer.changeSize(
            1, max(0, available - rows_height - each_side),
            QSizePolicy.Policy.Minimum, QSizePolicy.Policy.Fixed)
        self._volume_outer_layout.invalidate()
        self._volume_outer_layout.activate()

    # =========================================================================
    # Page 1 : TEMPO, STYLE, ARRANGER
    # =========================================================================

    def _build_page1(self) -> QWidget:
        page = QWidget()
        layout = QVBoxLayout(page)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.setSpacing(sc(10))

        top_row = QHBoxLayout()
        top_row.setSpacing(sc(20))
        top_row.addWidget(self._build_tempo_panel(), 1)
        top_row.addWidget(self._build_style_panel(), 1)
        layout.addLayout(top_row)

        layout.addWidget(self._build_page1_arranger_panel())

        return page

    # --- Panneau TEMPO (haut gauche) -----------------------------------------

    def _build_tempo_panel(self) -> QWidget:
        frame = RoundedIvoryFrame()
        layout = QVBoxLayout(frame)
        layout.setContentsMargins(sc(18), sc(20), sc(18), sc(14))
        layout.setSpacing(sc(10))
        layout.addWidget(PlateTitle("TEMPO"))

        layout.addStretch(1)

        led_wrap = QHBoxLayout()
        led_wrap.addStretch(1)
        self.beat_leds = BeatLedRow(diameter=24)
        led_wrap.addWidget(self.beat_leds)
        led_wrap.addStretch(1)
        layout.addLayout(led_wrap)

        # Espace vertical explicite (au-dela du sc(10) partage par defaut
        # entre tous les widgets du panneau) entre la rangee de LEDs et les
        # controles de tempo -- voir decision utilisateur, meme principe que
        # l'espacement entre afficheurs du panneau STYLE.
        layout.addSpacing(sc(34))

        tempo_row = QHBoxLayout()
        tempo_row.addStretch(1)
        tempo_row.setSpacing(sc(6))
        self.tempo_minus = GlyphButton("minus", size=(CONTROL_HEIGHT, CONTROL_HEIGHT))
        self.tempo_display = _make_seven_segment(3)
        self.tempo_plus = GlyphButton("plus", size=(CONTROL_HEIGHT, CONTROL_HEIGHT))
        self.tempo_minus.clicked.connect(self._on_tempo_minus)
        self.tempo_plus.clicked.connect(self._on_tempo_plus)
        tempo_row.addWidget(self.tempo_minus)
        tempo_row.addWidget(self.tempo_display)
        tempo_row.addWidget(self.tempo_plus)
        tempo_row.addStretch(1)
        layout.addLayout(tempo_row)

        layout.addStretch(1)

        self._tempo_frame = frame
        return frame

    # --- Panneau STYLE (haut droite) -----------------------------------------

    def _build_style_panel(self) -> QWidget:
        frame = RoundedIvoryFrame()
        layout = QVBoxLayout(frame)
        layout.setContentsMargins(sc(16), sc(14), sc(16), sc(14))
        layout.setSpacing(sc(10))
        layout.addWidget(PlateTitle("STYLE"))

        # Espaceurs ajustables (valeur de depart = ancien addSpacing(34)) --
        # corriges APRES coup dans _align_style_rows_with_tempo (voir
        # showEvent) pour que le centre de family_nav tombe exactement sur
        # le centre de la rangee de LEDs du panneau TEMPO, et le centre de
        # style_nav sur le centre de la rangee de controle du tempo -- voir
        # decision utilisateur : TEMPO sert de reference, jamais modifie.
        self._style_top_spacer = QSpacerItem(
            0, sc(34), QSizePolicy.Policy.Minimum, QSizePolicy.Policy.Fixed)
        layout.addItem(self._style_top_spacer)

        self.family_nav = NavigableDisplay(
            self._families, digits=15, use_dot_matrix=True,
            digit_min_size=DOT_CELL_SIZE, margins=DIGIT_MARGINS, spacing=DIGIT_SPACING,
        )
        self.family_nav.changed.connect(self._on_family_changed)
        layout.addWidget(self.family_nav, 0, Qt.AlignmentFlag.AlignLeft)

        self._style_mid_spacer = QSpacerItem(
            0, sc(34), QSizePolicy.Policy.Minimum, QSizePolicy.Policy.Fixed)
        layout.addItem(self._style_mid_spacer)

        self.style_nav = NavigableDisplay(
            [], digits=15, use_dot_matrix=True,
            digit_min_size=DOT_CELL_SIZE, margins=DIGIT_MARGINS, spacing=DIGIT_SPACING,
        )
        self.style_nav.changed.connect(self._on_style_changed)
        layout.addWidget(self.style_nav, 0, Qt.AlignmentFlag.AlignLeft)

        layout.addStretch(1)
        self._style_frame = frame
        self._style_layout = layout
        return frame

    # --- Panneau ARRANGER (page 1, pleine largeur) --------------------------
    #
    # Grille a 6 colonnes, largeur = celle des boutons MAIN A-D/STOP/START
    # (rangee 0) -- garantit nativement tous les alignements de bords/centres
    # demandes par gui_spec.txt pour la rangee 1 (INTRO/afficheur/ENDING/
    # afficheur/accord), sans mesure empirique : une cellule de grille non
    # entierement remplie par son widget laisse simplement le widget suivant
    # commencer exactement a la limite de colonne suivante. Verifie
    # programmatiquement (widget.x()/width() compares entre rangees) avant
    # integration ici, pas seulement a l'oeil.

    def _build_page1_arranger_panel(self) -> QWidget:
        frame = RoundedIvoryFrame()
        outer = QVBoxLayout(frame)
        outer.setContentsMargins(sc(18), sc(20), sc(18), sc(20))
        outer.setSpacing(sc(14))
        outer.addWidget(PlateTitle("ARRANGER"))

        grid = QGridLayout()
        grid.setHorizontalSpacing(sc(10))
        # Espace vertical augmente entre les deux rangees (etait sc(14)) --
        # voir decision utilisateur.
        grid.setVerticalSpacing(sc(48))

        btn_w = 150

        # --- Rangee 0 : MAIN A-D / STOP / START -----------------------------
        # Hauteur alignee sur celle des boutons DRUMS/BASS/OTHERS (page 2)
        # -- voir decision utilisateur. _transport_button_size() renvoie deja
        # une hauteur mise a l'echelle (sc() applique en interne) ; on
        # l'applique donc directement via setFixedHeight APRES
        # construction, pas via le parametre size (qui la re-multiplierait
        # par sc() une seconde fois) -- meme technique que
        # _InstrumentToggleRow.toggle_btn.setFixedHeight(transport_h).
        _, main_row_h = _transport_button_size()
        self.main_buttons = [
            RectLedButton(f"MAIN {letter}", led_color="red", size=(btn_w, CONTROL_HEIGHT))
            for letter in "ABCD"
        ]
        self.stop_btn = RectLedButton("STOP", led_color="red", size=(btn_w, CONTROL_HEIGHT))
        self.start_btn = RectLedButton("START", led_color="green", size=(btn_w, CONTROL_HEIGHT))
        for btn in (*self.main_buttons, self.stop_btn, self.start_btn):
            btn.setFixedHeight(main_row_h)

        for col, btn in enumerate(self.main_buttons):
            grid.addWidget(btn, 0, col)
        grid.addWidget(self.stop_btn, 0, 4)
        grid.addWidget(self.start_btn, 0, 5)

        # MAIN A-D mutuellement exclusifs, MAIN A actif par defaut (voir
        # gui_spec.txt) -- chaque changement envoie select_main au moteur,
        # qui decide seul (Fill sur place/transition/simple selection selon
        # qu'il joue deja ou non, voir decisions.md) : le dashboard n'a pas
        # a connaitre cette logique, juste a annoncer le choix de
        # l'utilisateur.
        # always_notify=True : indispensable pour MAIN A-D -- voir
        # ButtonGroup.always_notify (bug reel trouve sur materiel : sans
        # ca, un clic pouvait silencieusement ne rien faire des que le
        # clignotement de LED ou un changement de style desynchronisait
        # l'etat interne du groupe de l'etat reellement affiche).
        self.main_group = ButtonGroup(self.main_buttons, default_index=0, always_notify=True)
        self.main_group.set_on_change(self._on_main_selected)

        # START/STOP mutuellement exclusifs, STOP actif par defaut -- reutilise
        # ButtonGroup/RectLedButton.set_active() pour piloter a la fois
        # l'aspect enfonce ET la LED integree en un seul appel (plus besoin
        # de gerer des LED separees comme l'ancienne _centered_led).
        self.transport_group = ButtonGroup([self.start_btn, self.stop_btn], default_index=1)
        self.transport_group.set_on_change(self._on_transport_changed)

        # --- Rangee 1 : INTRO / afficheur / ENDING / afficheur / accord -----
        # Hauteur des boutons INTRO/ENDING alignee sur celle des boutons
        # MAIN X (main_row_h, meme rangee de reference que la rangee 0) --
        # voir decision utilisateur. Les afficheurs 7-segments associes
        # (62px, plus petits) restent centres verticalement dans la meme
        # cellule de grille (AlignVCenter, deja en place ci-dessous) : comme
        # intro_btn/ending_btn occupent exactement toute la hauteur de la
        # rangee (celle-ci est dimensionnee sur eux), leur propre centre
        # tombe naturellement au milieu de la rangee -- au meme endroit que
        # celui de l'afficheur centre, sans calcul supplementaire.
        self.intro_btn = RectLedButton("INTRO", led_color="red", size=(btn_w, CONTROL_HEIGHT), font_size=15)
        self.intro_display = SevenSegmentDisplay(digits=1, digit_min_size=(28, 50))
        self.ending_btn = RectLedButton("ENDING", led_color="red", size=(btn_w, CONTROL_HEIGHT), font_size=15)
        self.ending_display = SevenSegmentDisplay(digits=1, digit_min_size=(28, 50))
        self.intro_btn.setFixedHeight(main_row_h)
        self.ending_btn.setFixedHeight(main_row_h)
        # 12 caracteres : marge confortable pour les accords de jazz complexes
        # (\"Dbmaj7#11\", tronque si besoin -- voir DotMatrixDisplay.set_text).
        # Verifie programmatiquement : bord droit == bord droit de START avec
        # ce nombre de caracteres exactement (voir commentaire de classe).
        self.chord_display = _make_dot_matrix(12)

        self._intro_letters = ["A", "B", "C"]
        self._ending_letters = ["A", "B", "C"]
        self._intro_index = 0
        self._ending_index = 0
        self._last_requested_main_letter = "A"  # voir _on_main_selected
        self._last_section_kind = None  # voir _on_engine_transport_state
        self.intro_display.set_text(self._intro_letters[self._intro_index])
        self.ending_display.set_text(self._ending_letters[self._ending_index])
        self.intro_btn.clicked.connect(self._on_intro_clicked)
        self.ending_btn.clicked.connect(self._on_ending_clicked)

        grid.addWidget(self.intro_btn, 1, 0)
        grid.addWidget(self.intro_display, 1, 1,
                        alignment=Qt.AlignmentFlag.AlignLeft | Qt.AlignmentFlag.AlignVCenter)
        # ENDING sous STOP, son afficheur sous START (bord gauche aligne
        # avec START), l'afficheur d'accord sous MAIN C/D (bord gauche
        # aligne avec MAIN C) -- voir decision utilisateur. AlignLeft
        # (deja en place) aligne naturellement chaque widget sur le bord
        # gauche de SA colonne de grille, partagee avec la rangee 0 --
        # aucun calcul de position manuel necessaire, la grille s'en
        # charge d'elle-meme des lors que la colonne est correcte.
        grid.addWidget(self.chord_display, 1, 2, 1, 2,
                        alignment=Qt.AlignmentFlag.AlignLeft | Qt.AlignmentFlag.AlignVCenter)
        grid.addWidget(self.ending_btn, 1, 4)
        grid.addWidget(self.ending_display, 1, 5,
                        alignment=Qt.AlignmentFlag.AlignLeft | Qt.AlignmentFlag.AlignVCenter)

        outer.addLayout(grid)
        outer.addStretch(1)

        self._page1_arranger_frame = frame
        return frame

    # =========================================================================
    # Page 2 : METRONOME, ARRANGER, VOLUME
    # =========================================================================

    def _build_page2(self) -> QWidget:
        page = QWidget()
        layout = QVBoxLayout(page)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.setSpacing(sc(10))

        layout.addWidget(self._build_metronome_panel())

        bottom_row = QHBoxLayout()
        bottom_row.setSpacing(sc(20))
        bottom_row.addWidget(self._build_page2_arranger_panel(), 1)
        bottom_row.addWidget(self._build_volume_panel(), 1)
        layout.addLayout(bottom_row)

        return page

    # --- Panneau METRONOME (pleine largeur, en haut) ------------------------

    def _build_metronome_panel(self) -> QWidget:
        frame = RoundedIvoryFrame()
        layout = QVBoxLayout(frame)
        # Marges haut/bas augmentees (etaient 14, resultat trop bas/etriqué
        # -- voir decision utilisateur "augmente la hauteur des 3 panels").
        layout.setContentsMargins(sc(18), sc(30), sc(18), sc(30))
        layout.setSpacing(sc(10))
        layout.addWidget(PlateTitle("FUNCTIONS"))

        layout.addStretch(1)
        row = QHBoxLayout()
        row.setSpacing(sc(20))
        row.addStretch(1)
        # METRO 3/4, METRO 4/4, ARRANGER, CHORD SUST. : RectLedButton (LED
        # rectangulaire integree, plus de LED separee au-dessus -- voir
        # decision utilisateur), meme largeur ET hauteur que DRUMS/BASS/
        # OTHERS (page 2, voir _transport_button_size). METRO 3/4/METRO
        # 4/4/ARRANGER restent mutuellement exclusifs (ButtonGroup) ;
        # CHORD SUST. est une simple bascule independante, deplacee ici
        # depuis l'ancien panneau ARRANGER de la page 2, LED verte (pas
        # rouge comme les 3 autres -- voir decision utilisateur).
        row_w, row_h = _transport_button_size()
        self.metro44_btn = RectLedButton("METRO 4/4", led_color="red", size=(row_w, CONTROL_HEIGHT))
        self.metro34_btn = RectLedButton("METRO 3/4", led_color="red", size=(row_w, CONTROL_HEIGHT))
        self.arranger_btn = RectLedButton("ARRANGER", led_color="red", size=(row_w, CONTROL_HEIGHT))
        self.chord_sustain_btn = RectLedButton("CHORD SUST.", led_color="green", size=(row_w, CONTROL_HEIGHT))
        # Actif par defaut (voir decision utilisateur) -- l'etat visuel
        # SEUL ne suffit pas : le moteur demarre avec sustain_mode_=false
        # par defaut (NoteHoldTracker), donc la commande OSC correspondante
        # doit aussi partir au demarrage pour que les deux cotes soient
        # d'accord des le depart (meme principe que le bug Intro/Main/
        # Ending deja rencontre et corrige).
        self.chord_sustain_btn.set_active(True)
        self.osc.set_chord_sustain(True)
        for btn in (self.metro44_btn, self.metro34_btn, self.arranger_btn, self.chord_sustain_btn):
            btn.setFixedHeight(row_h)
        row.addWidget(self.metro44_btn)
        row.addWidget(self.metro34_btn)
        row.addWidget(self.arranger_btn)
        row.addWidget(self.chord_sustain_btn)
        row.addStretch(1)
        self.mode_group = ButtonGroup(
            [self.metro34_btn, self.metro44_btn, self.arranger_btn],
            default_index=MODE_ARRANGER,
        )
        self.mode_group.set_on_change(self._on_mode_changed)
        self.chord_sustain_btn.clicked.connect(self._on_chord_sustain_clicked)
        layout.addLayout(row)
        layout.addStretch(1)

        frame.setFixedHeight(frame.sizeHint().height())
        return frame

    # --- Panneau ARRANGER (bas gauche, page 2) ------------------------------

    def _build_page2_arranger_panel(self) -> QWidget:
        frame = RoundedIvoryFrame()
        layout = QVBoxLayout(frame)
        # Marge haute alignee sur celle de VOLUME (sc(20)) -- etait sc(30),
        # ce qui abaissait le titre ARRANGER par rapport a celui de VOLUME.
        # Voir decision utilisateur "aligne les titres... en remontant le
        # titre ARRANGER".
        layout.setContentsMargins(sc(16), sc(20), sc(16), sc(20))
        layout.setSpacing(sc(10))
        layout.addWidget(PlateTitle("ARRANGER"))
        layout.addStretch(1)

        # DRUMS/BASS/OTHERS, deplaces ici depuis l'ancien panneau
        # INSTRUMENTS de la page 1 (voir gui_spec.txt : "il faut placer les
        # boutons DRUMS, BASS et OTHERS qui se trouvaient sur la page 1")
        # -- partie haute du panneau, disposition horizontale inchangee
        # (voir _InstrumentToggleRow, _rebuild_instrument_rows).
        self._instruments_layout = QHBoxLayout()
        self._instruments_layout.setSpacing(sc(16))
        self._instruments_layout.addStretch(1)
        layout.addLayout(self._instruments_layout)

        max_groups = max(
            (len(groups) for styles in self._catalog.values()
             for (_id, _name, groups) in styles),
            default=3,
        )
        probe_rows = [_InstrumentToggleRow(f"_probe{i}", [], self.osc)
                      for i in range(max_groups)]
        for row in probe_rows:
            self._instruments_layout.addWidget(row)
        self._instruments_panel_probe_height = frame.sizeHint().height()
        for row in probe_rows:
            self._instruments_layout.removeWidget(row)
            row.setParent(None)
            row.deleteLater()
        self._instruments_layout.addStretch(1)

        layout.addStretch(1)
        self._page2_arranger_frame = frame
        return frame

    # --- Panneau VOLUME (bas droite, page 2) --------------------------------

    def _build_volume_panel(self) -> QWidget:
        frame = RoundedIvoryFrame()
        outer = QVBoxLayout(frame)
        # Marges haut/bas augmentees (etaient 8) -- voir decision
        # utilisateur "augmente la hauteur des 3 panels".
        outer.setContentsMargins(sc(30), sc(20), sc(30), sc(20))
        outer.setSpacing(sc(10))
        outer.addWidget(PlateTitle("VOLUME"))

        # Espaceurs ajustables (pas de simples stretch a poids egal) :
        # corriges APRES coup (voir _center_volume_rows, appele depuis
        # showEvent une fois la fenetre a sa taille finale -- meme
        # technique que _center_section_display_on_tempo) pour que le bloc
        # de lignes (afficheurs + boutons -/+, qui le suivent puisqu'ils
        # sont dans la meme ligne) soit exactement centre entre le bas du
        # titre et le haut de MASTER. Un simple partage a parts egales de
        # deux addStretch(1) ne suffisait pas : l'espace fixe qui existait
        # avant MASTER faussait la symetrie visuelle malgre des poids de
        # stretch identiques.
        self._volume_top_spacer = QSpacerItem(1, 0, QSizePolicy.Policy.Minimum, QSizePolicy.Policy.Fixed)
        outer.addItem(self._volume_top_spacer)
        self._volume_layout = QVBoxLayout()
        self._volume_layout.setSpacing(sc(3))
        outer.addLayout(self._volume_layout)

        self._volume_bottom_spacer = QSpacerItem(1, 0, QSizePolicy.Policy.Minimum, QSizePolicy.Policy.Fixed)
        outer.addItem(self._volume_bottom_spacer)

        master_row = QHBoxLayout()
        master_row.setSpacing(sc(10))
        master_label = QLabel("MASTER")
        master_label.setFont(vintage_font(sc(13)))
        master_label.setStyleSheet(f"color: {PAL.CREAM.name()};")
        # Curseur agrandi pour l'ergonomie tactile (etait handle_width=34,
        # track_height=46 par defaut) -- voir decision utilisateur.
        self.master_volume = LinearSlider(value=90, handle_width=54, track_height=CONTROL_HEIGHT)
        self.master_volume.changed.connect(self._on_master_volume_changed)
        master_row.addWidget(master_label)
        master_row.addWidget(self.master_volume, 1)
        outer.addLayout(master_row)

        # Meme principe de sonde que _build_instruments_panel (voir ce
        # commentaire pour le pourquoi) -- valeurs mesurees separement,
        # les deux panneaux n'ayant pas le meme contenu (celui-ci a en plus
        # la rangee MASTER).
        max_groups = max(
            (len(groups) for styles in self._catalog.values()
             for (_id, _name, groups) in styles),
            default=3,
        )
        probe_rows = [_InstrumentVolumeRow(f"_probe{i}", [], self.osc, initial_volume=0)
                      for i in range(max_groups)]
        for row in probe_rows:
            self._volume_layout.addWidget(row)
        self._volume_panel_max_height = frame.sizeHint().height()
        for row in probe_rows:
            self._volume_layout.removeWidget(row)
            row.setParent(None)
            row.deleteLater()

        self._volume_frame = frame
        self._volume_outer_layout = outer
        return frame

    def _rebuild_instrument_rows(self, groups: list[tuple[str, list[str]]]) -> None:
        """Reconstruit EN MEME TEMPS les lignes du panneau INSTRUMENTS
        (page 1, activer/desactiver) et celles du panneau VOLUME (page 2,
        reglage fin) -- les deux representent les memes groupes reels pour
        le style courant, voir _InstrumentToggleRow/_InstrumentVolumeRow."""
        for row in self._instrument_toggle_rows:
            row.setParent(None)
        self._instrument_toggle_rows.clear()

        for row in self._instrument_volume_rows:
            row.setParent(None)
        self._instrument_volume_rows.clear()

        for group_label, instruments in groups:
            toggle_row = _InstrumentToggleRow(group_label, instruments, self.osc)
            # insertWidget, pas addWidget : _instruments_layout a un stretch
            # en TETE et un en QUEUE (pour centrer la rangee horizontalement,
            # voir _build_instruments_panel) -- un simple addWidget ajouterait
            # apres le stretch de queue, poussant tous les boutons a droite
            # au lieu de les centrer. Index = 1 (apres le premier stretch) +
            # nombre de boutons deja inseres cette fois-ci.
            self._instruments_layout.insertWidget(1 + len(self._instrument_toggle_rows), toggle_row)
            self._instrument_toggle_rows.append(toggle_row)

            volume_row = _InstrumentVolumeRow(group_label, instruments, self.osc, initial_volume=80)
            self._volume_layout.addWidget(volume_row)
            self._instrument_volume_rows.append(volume_row)

        # Sans cet appel explicite, les widgets nouvellement ajoutes restent
        # a leur geometrie par defaut (0,0, taille du parent) au lieu
        # d'etre positionnes par le layout -- constate en pratique (lignes
        # du panneau VOLUME toutes superposees a (0,0,640,480) au lieu
        # d'etre empilees a leur taille naturelle), pas seulement theorique.
        self._instruments_layout.activate()
        self._volume_layout.activate()

    # --- Callbacks ----------------------------------------------------------

    def _on_family_changed(self, index: int) -> None:
        family = self._families[index] if self._families else None
        styles = self._catalog.get(family, []) if family else []
        style_labels = [label for (_id, label, _instr) in styles]
        self.style_nav.set_items(style_labels, reset_to_first=True)
        self._on_style_changed(0)

    def _on_style_changed(self, index: int) -> None:
        family = self._families[self.family_nav.current_index()] if self._families else None
        styles = self._catalog.get(family, []) if family else []
        if not styles or index >= len(styles):
            self._rebuild_instrument_rows([])
            return
        style_id, _label, groups = styles[index]
        self._rebuild_instrument_rows(groups)
        self.osc.select_style(style_id)
        self._reset_intro_ending_main_selection()

    def _reset_intro_ending_main_selection(self) -> None:
        """Remet l'affichage Intro/Ending/Main a 'A' et renvoie les
        commandes OSC correspondantes -- a appeler a chaque changement de
        style. Le moteur reinitialise deja selected_intro_letter/
        selected_ending_letter/selected_main_letter en interne a chaque
        SelectStyleCommand (voir main.cpp), mais rien cote dashboard ne
        suivait ce reset avant ce correctif : l'affichage restait bloque
        sur l'ancienne selection (ex. Intro C) alors que le moteur, lui,
        etait deja revenu a 'A' en interne -- bug reel trouve : changer de
        style puis appuyer sur START sans re-toucher Intro/Ending/Main
        ignorait silencieusement la selection affichee. Renvoyer les
        commandes OSC est redondant avec le reset deja fait par le moteur
        (defense en profondeur, pas une necessite stricte a ce jour) mais
        rend ce correctif robuste meme si le comportement du moteur change
        un jour."""
        self._intro_index = 0
        self._ending_index = 0
        self._last_requested_main_letter = "A"
        self.intro_display.set_text(self._intro_letters[0])
        self.ending_display.set_text(self._ending_letters[0])
        self.osc.select_intro("A")
        self.osc.select_ending("A")
        for i, btn in enumerate(self.main_buttons):
            btn.set_active(i == 0)
        self.osc.select_main("A")

    def _on_mode_changed(self, index: int) -> None:
        self._refresh_tempo_display()
        self.beat_leds.clear()
        # Plus besoin de synchroniser des LED separement : ButtonGroup
        # appelle deja set_active() sur chaque RectLedButton du groupe, qui
        # pilote lui-meme sa LED integree.
        # Rien d'autre : le mode ne démarre qu'au clic sur START (voir
        # décision utilisateur -- METRO 3/4 / METRO 4/4 / ARRANGER ne font
        # que sélectionner ce qui démarrera).

    def _is_metronome_mode(self) -> bool:
        return self.mode_group.current_index() in (MODE_METRO_3_4, MODE_METRO_4_4)

    def _tempo_bounds(self) -> tuple[int, int]:
        return (METRONOME_TEMPO_MIN, METRONOME_TEMPO_MAX) if self._is_metronome_mode() else (TEMPO_MIN, TEMPO_MAX)

    def _on_tempo_minus(self) -> None:
        lo, _hi = self._tempo_bounds()
        if self._is_metronome_mode():
            self._metronome_tempo = max(lo, self._metronome_tempo - 1)
            self.osc.set_metronome_tempo(self._metronome_tempo)
        else:
            self._arranger_tempo = max(lo, self._arranger_tempo - 1)
            self.osc.set_tempo(self._arranger_tempo)
        self._refresh_tempo_display()

    def _on_tempo_plus(self) -> None:
        _lo, hi = self._tempo_bounds()
        if self._is_metronome_mode():
            self._metronome_tempo = min(hi, self._metronome_tempo + 1)
            self.osc.set_metronome_tempo(self._metronome_tempo)
        else:
            self._arranger_tempo = min(hi, self._arranger_tempo + 1)
            self.osc.set_tempo(self._arranger_tempo)
        self._refresh_tempo_display()

    def _refresh_tempo_display(self) -> None:
        value = self._metronome_tempo if self._is_metronome_mode() else self._arranger_tempo
        self.tempo_display.set_value(value)

    def set_current_beat(self, beat_index: int) -> None:
        """A appeler par le client OSC quand le moteur signale le temps
        courant (increment futur) -- allume la LED correspondante. En mode
        Metro 3/4, seules les LED 0-2 doivent être pilotées par l'appelant
        (la 4e reste toujours éteinte, cf. décision utilisateur)."""
        self._current_beat = beat_index
        self.beat_leds.set_beat(beat_index)

    def _on_chord_sustain_clicked(self) -> None:
        enabled = not self.chord_sustain_btn.is_active()
        self.chord_sustain_btn.set_active(enabled)  # pilote deja l'aspect ET la LED integree
        self.osc.set_chord_sustain(enabled)

    def _on_main_selected(self, index: int) -> None:
        """Un seul chemin, qu'on soit a l'arret ou en train de jouer : le
        dashboard annonce juste le choix (select_main), c'est le moteur qui
        decide seul du comportement exact (simple selection avant START,
        Fill sur place/transition une fois lance) -- voir decisions.md.

        Memorise aussi la lettre demandee (_last_requested_main_letter) --
        bug reel trouve sur materiel : deduire la cible du Fill clignotant
        depuis le NOM de la section jouee (ex. \"fillAB\" -> cible B) se
        trompe des que le style n'a pas de fill de transition dedie pour
        cette paire precise et retombe sur \"fillAA\" (sur place, cote
        moteur -- voir find_transition_fill) : la derniere lettre du nom
        redevient alors A, pas la vraie cible B. La lettre REELLEMENT
        demandee ici est fiable dans tous les cas, contrairement au nom de
        la section effectivement jouee."""
        letter = "ABCD"[index]
        self._last_requested_main_letter = letter
        self.osc.select_main(letter)

    def _on_intro_clicked(self) -> None:
        """Bouton cyclique A->B->C->A -- simple selection, ne joue jamais
        rien (voir gui_spec.txt), prise en compte au prochain START cote
        moteur."""
        self._intro_index = (self._intro_index + 1) % len(self._intro_letters)
        letter = self._intro_letters[self._intro_index]
        self.intro_display.set_text(letter)
        self.osc.select_intro(letter)

    def _on_ending_clicked(self) -> None:
        """Bouton cyclique A->B->C->A -- simple selection, ne joue jamais
        rien (voir gui_spec.txt), prise en compte au prochain STOP cote
        moteur."""
        self._ending_index = (self._ending_index + 1) % len(self._ending_letters)
        letter = self._ending_letters[self._ending_index]
        self.ending_display.set_text(letter)
        self.osc.select_ending(letter)

    def _on_transport_changed(self, index: int) -> None:
        # RectLedButton.set_active() (appele par ButtonGroup) pilote deja
        # l'aspect enfonce ET la LED integree en un seul appel -- plus
        # besoin de gerer des LED separees ici, contrairement a l'ancienne
        # disposition (_centered_led).
        if index == 0:
            self._on_start_clicked()
        else:
            self._on_stop_clicked()

    def _on_start_clicked(self) -> None:
        mode = self.mode_group.current_index()
        if mode == MODE_METRO_3_4:
            self.osc.set_metronome_meter(3)
            self.osc.metronome_start()
        elif mode == MODE_METRO_4_4:
            self.osc.set_metronome_meter(4)
            self.osc.metronome_start()
        else:
            self.osc.start()

    def _on_stop_clicked(self) -> None:
        mode = self.mode_group.current_index()
        if mode in (MODE_METRO_3_4, MODE_METRO_4_4):
            self.osc.metronome_stop()
        else:
            self.osc.stop()
        self.beat_leds.clear()

    # --- Statut reçu du moteur ------------------------------------------------

    def _on_engine_transport_state(self, pattern_id: str) -> None:
        """Synchronise TOUTES les LED de section (MAIN A-D, INTRO, ENDING)
        sur ce que le moteur joue REELLEMENT -- essentiel quand le moteur
        bascule tout seul via un Fill de transition (voir decisions.md :
        select_main declenche un Fill puis atterrit sur la cible, sans
        reconfirmation explicite du dashboard).

        Principe unique applique aux trois cas (voir decision utilisateur) :
        LED fixe = section qui boucle (MAIN) ; LED clignotante = section
        qui se joue une seule fois puis passe la main (FILL/INTRO/ENDING).
        Chaine vide = arret complet (avec ou sans Ending -- meme signal
        dans les deux cas, voir main.cpp set_on_stop_requested) : toutes
        les LED s'eteignent.
        """
        match = _SECTION_NAME_RE.match(pattern_id)
        kind = match.group(1) if match else None
        letter = match.group(2) if match else ""

        # Verrouillage Style/Famille pendant la lecture (voir decision
        # utilisateur : changer de style en cours de jeu coupe net tout ce
        # qui est en cours -- doit passer par STOP). pattern_id non vide =
        # une section de l'arrangeur est en train de jouer ; vide = arret
        # complet -- ce signal ne concerne QUE l'arrangeur (mode Metronome
        # ne passe jamais par ici, voir main.cpp : ces callbacks
        # appartiennent a StyleOrchestrator specifiquement).
        is_playing = bool(pattern_id)
        self.family_nav.setEnabled(not is_playing)
        self.style_nav.setEnabled(not is_playing)

        if kind == "main":
            index = "ABCD".index(letter) if letter in "ABCD" else None
            for i, btn in enumerate(self.main_buttons):
                btn.set_blinking(False)
                btn.set_active(index is not None and i == index)
            # Un Main qui demarre suit toujours soit une Intro (qui doit
            # s'eteindre), soit un Fill (deja gere par la branche "fill"
            # ci-dessous, mais un set_blinking(False) redondant ici est
            # sans effet si deja faux) -- coupe dans tous les cas.
            self.intro_btn.set_blinking(False)

        elif kind == "fill":
            # Bug reel trouve sur materiel : deduire la cible depuis la
            # DERNIERE lettre du nom joue (letter[-1]) se trompe des que le
            # moteur retombe sur un fill "sur place" (ex. "fillAA") faute
            # de fill de transition dedie pour cette paire precise dans le
            # style (voir find_transition_fill cote moteur) -- la cible
            # REELLEMENT demandee par l'utilisateur (_last_requested_
            # main_letter, mise a jour par _on_main_selected) est fiable
            # dans tous les cas, contrairement au nom de la section
            # effectivement jouee.
            target = self._last_requested_main_letter
            index = "ABCD".index(target) if target in "ABCD" else None
            for i, btn in enumerate(self.main_buttons):
                btn.set_active(False)
                btn.set_blinking(index is not None and i == index)

        elif kind == "intro":
            self.intro_btn.set_active(False)
            self.intro_btn.set_blinking(True)
            for btn in self.main_buttons:
                btn.set_active(False)
                btn.set_blinking(False)

        elif kind == "ending":
            self.ending_btn.set_active(False)
            self.ending_btn.set_blinking(True)
            # Le MAIN qui jouait jusqu'ici s'eteint exactement au moment ou
            # l'Ending demarre reellement (pas au moment ou STOP a ete
            # appuye -- voir decision utilisateur : la mesure en cours se
            # termine dabord, LED inchangee jusque-la).
            for btn in self.main_buttons:
                btn.set_active(False)
                btn.set_blinking(False)

        else:
            # Chaine vide (ou motif non reconnu) : arret complet, avec ou
            # sans Ending -- toutes les LED de section s'eteignent.
            self.intro_btn.set_active(False)
            self.intro_btn.set_blinking(False)
            self.ending_btn.set_active(False)
            self.ending_btn.set_blinking(False)
            for btn in self.main_buttons:
                btn.set_active(False)
                btn.set_blinking(False)
            # Voir decision utilisateur : apres la fin d'un ENDING (et
            # seulement dans ce cas), MAIN A redevient la selection
            # affichee pour le prochain demarrage -- reflete cote dashboard
            # ce que le moteur fait deja de son cote (voir main.cpp,
            # set_on_stop_requested). _last_section_kind retient le DERNIER
            # type de section reellement joue avant cet arret.
            if self._last_section_kind == "ending":
                self._last_requested_main_letter = "A"
                self.main_buttons[0].set_active(True)

        self._last_section_kind = kind

    def _on_engine_tempo(self, bpm: float) -> None:
        if self._is_metronome_mode():
            self._metronome_tempo = round(bpm)
        else:
            self._arranger_tempo = round(bpm)
        self._refresh_tempo_display()

    def _on_engine_style_tempo(self, bpm: float) -> None:
        """Tempo par defaut du style qui vient d'etre selectionne (envoye par
        le moteur des la selection, sans attendre START). Met a jour le tempo
        de l'ARRANGEUR uniquement : en mode metronome, l'afficheur continue de
        montrer le tempo du metronome (il sera rafraichi au retour en mode
        ARRANGER, voir _on_mode_changed)."""
        self._arranger_tempo = round(bpm)
        self._refresh_tempo_display()

    def _on_master_volume_changed(self, value: int) -> None:
        self.osc.set_master_volume(value / 100.0)
