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
import re
from pathlib import Path
from typing import Optional

from PySide6.QtCore import Qt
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
from .vintage.led_indicator import BeatLedRow, LedIndicator
from .vintage.linear_slider import LinearSlider
from .vintage.swipe_navigator import SwipeNavigator
from .osc_client import ArrangerOscClient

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


def _format_section_label(pattern_id: str) -> str:
    """"mainA" -> "MAIN A", "fillAA" -> "FILL IN AA", "introB" -> "INTRO B",
    "endingC" -> "ENDING C", "intro"/"ending" (sans suffixe) -> "INTRO"/
    "ENDING" -- convention de nommage camelCase de cadenza_core (StyParser),
    pas l'ancienne convention "main_a" a underscore de l'ancien workflow
    manuel (retire du depot, voir decisions.md) -- corrige apres avoir
    trouve que cette fonction ne reconnaissait plus aucun nom de section
    reel depuis l'integration de cadenza_core (elle faisait un split("_")
    sur des chaines qui n'en contiennent plus)."""
    if not pattern_id:
        return ""
    match = _SECTION_NAME_RE.match(pattern_id)
    if not match:
        return pattern_id.upper()
    kind, suffix = match.group(1), match.group(2)
    labels = {"main": "MAIN", "fill": "FILL IN", "intro": "INTRO", "ending": "ENDING"}
    prefix = labels[kind]
    return f"{prefix} {suffix}".strip()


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


def _labeled_button_with_led(label: str, led_color: str, width: int = 150,
                              font_size: int = 13) -> tuple[QWidget, LedIndicator, LabelButton]:
    """LED au-dessus d'un LabelButton, empiles verticalement -- utilise pour
    METRONOME (3 boutons mutuellement exclusifs) et CHORD SUST. (bouton
    bascule seul) sur la page 2. La LED reflete l'etat COURANT du bouton
    (allumee = enfonce/actif, eteinte = relache/inactif) -- pas un flash
    momentane -- voir decision utilisateur. L'appelant reste responsable de
    synchroniser led.set_on(...) a chaque changement d'etat (aucun lien
    automatique ici, ces boutons n'ont pas tous la meme logique de
    activation -- groupe radio pour METRONOME, bascule simple pour CHORD
    SUST.)."""
    container = QWidget()
    v = QVBoxLayout(container)
    v.setContentsMargins(0, 0, 0, 0)
    v.setSpacing(sc(8))
    led = LedIndicator(color=led_color, diameter=24)
    v.addWidget(led, alignment=Qt.AlignmentFlag.AlignHCenter)
    btn = LabelButton(label, size=(width, CONTROL_HEIGHT), font_size=font_size)
    v.addWidget(btn)
    return container, led, btn


def _make_dot_matrix(chars: int, glyph_mode: str = "chord") -> DotMatrixDisplay:
    return DotMatrixDisplay(
        chars=chars,
        cell_size=(sc(DOT_CELL_SIZE[0]), sc(DOT_CELL_SIZE[1])),
        margins=tuple(sc(m) for m in DIGIT_MARGINS),
        spacing=sc(DIGIT_SPACING),
        glyph_mode=glyph_mode,
    )


class _InstrumentToggleRow(QWidget):
    """Une unite du panneau INSTRUMENTS (page 1) : LED (temoin d'etat, voir
    plus bas) au-dessus d'un bouton bascule activer/desactiver -- memes
    dimensions que START/STOP/FILL (voir _transport_button_size, decision
    utilisateur : l'ecran laisse de la place pour des boutons plus grands
    ici). Le reglage de volume associe au meme groupe vit separement dans
    _InstrumentVolumeRow (panneau VOLUME, page 2).

    La LED reflete l'etat COURANT du bouton (allumee = actif/enfonce,
    eteinte = inactif/relache) -- pas un flash momentane comme celle de
    FILL : quand les 3 LED du panneau sont allumees, DRUMS/BASS/OTHERS sont
    tous actifs (voir decision utilisateur).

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
        layout.setSpacing(sc(8))

        self.led = LedIndicator(color="green", diameter=24)
        layout.addWidget(self.led, alignment=Qt.AlignmentFlag.AlignHCenter)

        transport_w, transport_h = _transport_button_size()
        self.toggle_btn = LabelButton(group_label, size=(transport_w, CONTROL_HEIGHT), font_size=19)
        self.toggle_btn.setMinimumHeight(transport_h)
        self.toggle_btn.set_active(True)
        self.toggle_btn.clicked.connect(self._on_toggle_clicked)
        layout.addWidget(self.toggle_btn)

        self.led.set_on(True)  # actif par defaut -- LED synchronisee des le depart

    def _on_toggle_clicked(self) -> None:
        self._enabled = not self._enabled
        self.toggle_btn.set_active(self._enabled)
        self.led.set_on(self._enabled)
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

        LABEL_WIDTH = 150
        label = QLabel(group_label)
        label.setFont(vintage_font(sc(13)))
        label.setStyleSheet(f"color: {PAL.CREAM.name()};")
        label.setFixedWidth(sc(LABEL_WIDTH))

        # Largeur augmentee (hauteur inchangee, CONTROL_HEIGHT) -- voir
        # decision utilisateur. GlyphButton.setFixedSize() verrouille
        # correctement les deux dimensions independamment (pas le meme
        # piege que LinearSlider/SevenSegmentDisplay, qui n'utilisaient que
        # setMinimumHeight -- voir historique).
        MINUS_PLUS_WIDTH = 90
        self.minus_btn = GlyphButton("minus", size=(MINUS_PLUS_WIDTH, CONTROL_HEIGHT))
        self.display = _make_seven_segment(3)
        self.plus_btn = GlyphButton("plus", size=(MINUS_PLUS_WIDTH, CONTROL_HEIGHT))

        self.minus_btn.clicked.connect(self._on_minus)
        self.plus_btn.clicked.connect(self._on_plus)

        # Centrage horizontal du groupe moins/afficheur/plus sur la largeur
        # TOTALE de la ligne (donc du panneau VOLUME, aligne avec le titre
        # "VOLUME" lui-meme centre) -- voir decision utilisateur. Technique
        # Qt standard (deux stretch egaux autour d'un widget de taille
        # fixe), pas un calcul manuel de position : une tentative avec un
        # espaceur ajustable "mesure puis corrige" s'est averee fragile
        # (plusieurs bugs d'activation de layout en cascade, jamais
        # totalement fiable -- voir historique). Le label n'etant PAS dans
        # le groupe a centrer, on rajoute un espace fixe invisible de la
        # MEME largeur que le label a l'autre extremite : ca "equilibre"
        # les deux cotes, pour que les deux stretch centrent le groupe sur
        # la largeur totale et non sur le seul espace restant apres le
        # label.
        layout.addWidget(label)
        layout.addStretch(1)
        layout.addWidget(self.minus_btn)
        layout.addWidget(self.display)
        layout.addWidget(self.plus_btn)
        layout.addStretch(1)
        layout.addSpacing(sc(LABEL_WIDTH))  # equilibre le label, voir commentaire ci-dessus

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
        self.osc.beat_changed.connect(self.set_current_beat)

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

        # STYLE et INSTRUMENTS (page 1) doivent avoir EXACTEMENT la meme
        # hauteur (hauts et bas alignes) -- on prend le plus grand des deux
        # besoins naturels (INSTRUMENTS, dimensionne pour le pire cas du
        # catalogue) et on l'applique aux deux cadres. Meme principe pour
        # ARRANGER et VOLUME (page 2).
        common_height_p1 = max(self._instruments_panel_max_height, self._style_frame.sizeHint().height())
        self._style_frame.setFixedHeight(common_height_p1)
        self._instruments_frame.setFixedHeight(common_height_p1)

        common_height_p2 = max(self._volume_panel_max_height, self._page2_arranger_frame.sizeHint().height())
        self._page2_arranger_frame.setFixedHeight(common_height_p2)
        self._volume_frame.setFixedHeight(common_height_p2)

        self._on_family_changed(0)  # peuple le sélecteur de style + les instruments
        self._refresh_tempo_display()
        self.set_current_section("")  # rien tant que rien ne joue
        self.chord_display.set_text("")  # rien tant qu'aucun accord detecte

        self.osc.chord_changed.connect(self.chord_display.set_text)
        self.osc.start_listening()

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
        self._center_section_display_on_tempo()

    def _center_section_display_on_tempo(self) -> None:
        """Ajuste self._section_centering_spacer pour que le centre de
        section_display coincide exactement avec celui de tempo_display --
        par MESURE reelle une fois la fenetre a sa taille finale (voir
        showEvent), pas par une formule algebrique supposant la structure
        interne de la grille (une tentative en ce sens s'est revelee
        fausse : les deux lignes ne partagent pas le meme bord gauche pour
        une raison propre au fonctionnement de QGridLayout, pas creusee
        plus avant -- mesurer directement evite d'avoir a la comprendre)."""
        self._rhythm_layout.activate()
        delta = round(
            self.tempo_display.mapTo(self, self.tempo_display.rect().center()).x()
            - self.section_display.mapTo(self, self.section_display.rect().center()).x()
        )
        current_w = self._section_centering_spacer.sizeHint().width()
        self._section_centering_spacer.changeSize(
            max(0, current_w + delta), 1, QSizePolicy.Policy.Fixed, QSizePolicy.Policy.Minimum)
        self._rhythm_layout.invalidate()
        self._rhythm_layout.activate()

    # =========================================================================
    # Page 1 : RYTHME-TEMPO, STYLE, INSTRUMENTS
    # =========================================================================

    def _build_page1(self) -> QWidget:
        page = QWidget()
        layout = QVBoxLayout(page)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.setSpacing(sc(10))

        layout.addWidget(self._build_rhythm_panel())

        bottom_row = QHBoxLayout()
        bottom_row.setSpacing(sc(20))
        bottom_row.addWidget(self._build_style_panel(), 1)
        bottom_row.addWidget(self._build_instruments_panel(), 1)
        layout.addLayout(bottom_row)

        return page

    # --- Panneau RYTHME - TEMPO (pleine largeur, en haut) -------------------

    def _build_rhythm_panel(self) -> QWidget:
        frame = RoundedIvoryFrame()
        layout = QVBoxLayout(frame)
        # Marges haut/bas augmentees (etaient 14/6) -- voir decision
        # utilisateur "augmente la hauteur du panel RYTHME-TEMPO".
        layout.setContentsMargins(sc(18), sc(20), sc(18), sc(14))
        layout.setSpacing(sc(10))
        layout.addWidget(PlateTitle("RYTHME \u2014 TEMPO"))

        grid = QGridLayout()
        h_spacing = sc(30)
        v_spacing = sc(10)
        grid.setHorizontalSpacing(h_spacing)
        grid.setVerticalSpacing(v_spacing)

        # Les boutons de selection de mode (METRO 3/4 / METRO 4/4 /
        # ARRANGER) vivent desormais dans le panneau METRONOME de la page 2
        # (voir _build_metronome_panel) -- decision utilisateur. Ce panneau
        # ne garde donc que 2 colonnes (0 et 1 ci-dessous, ex-colonnes 1 et
        # 2) : LEDs/tempo/section, puis LEDs de statut + transport.

        # --- Colonne 0, ligne 0 : LEDs de battement --------------------------
        led_wrap = QHBoxLayout()
        led_wrap.addStretch(1)
        self.beat_leds = BeatLedRow(diameter=24)
        led_wrap.addWidget(self.beat_leds)
        led_wrap.addStretch(1)
        grid.addLayout(led_wrap, 0, 0)

        # --- Colonne 0, ligne 1 : reglage du tempo --------------------------
        tempo_row = QHBoxLayout()
        tempo_row.setSpacing(sc(6))
        self.tempo_minus = GlyphButton("minus", size=(CONTROL_HEIGHT, CONTROL_HEIGHT))
        self.tempo_display = _make_seven_segment(3)
        self.tempo_plus = GlyphButton("plus", size=(CONTROL_HEIGHT, CONTROL_HEIGHT))
        self.tempo_minus.clicked.connect(self._on_tempo_minus)
        self.tempo_plus.clicked.connect(self._on_tempo_plus)
        tempo_row.addWidget(self.tempo_minus)
        tempo_row.addWidget(self.tempo_display)
        tempo_row.addWidget(self.tempo_plus)
        grid.addLayout(tempo_row, 1, 0)

        # --- Colonne 0, ligne 2 : section en cours (INTRO/MAIN/FILL IN/ENDING) ---
        self.section_display = _make_dot_matrix(7, glyph_mode="text")
        section_row = QHBoxLayout()
        section_row.setContentsMargins(0, 0, 0, 0)
        # Espaceur ajustable : corrige APRES coup (voir plus bas, une fois le
        # panneau entierement construit) pour que le CENTRE de
        # section_display tombe exactement sur le centre de tempo_display --
        # PAS une constante mesuree empiriquement a la main : une valeur en
        # dur s'est deja revelee fragile (91px de decalage constate apres un
        # remaniement du reste de la grille qui semblait pourtant sans
        # rapport). Voir _center_section_display_on_tempo ci-dessous.
        self._section_centering_spacer = QSpacerItem(
            0, 1, QSizePolicy.Policy.Fixed, QSizePolicy.Policy.Minimum)
        section_row.addItem(self._section_centering_spacer)
        section_row.addWidget(self.section_display)
        section_row.addStretch(1)
        grid.addLayout(section_row, 2, 0, alignment=Qt.AlignmentFlag.AlignLeft)

        # --- Colonne 1, ligne 0 : LEDs de statut START/STOP/FILL, centrees
        # sur chaque bouton --------------------------------------------------
        def _centered_led(button_width_ref: int, color: str) -> tuple[QWidget, LedIndicator]:
            wrap = QWidget()
            wrap.setFixedWidth(sc(button_width_ref))
            wl = QHBoxLayout(wrap)
            wl.setContentsMargins(0, 0, 0, 0)
            wl.addStretch(1)
            led = LedIndicator(color=color, diameter=24)
            wl.addWidget(led)
            wl.addStretch(1)
            return wrap, led

        status_led_row = QHBoxLayout()
        status_led_row.setSpacing(sc(12))
        start_wrap, self.start_led = _centered_led(170, "green")
        stop_wrap, self.stop_led = _centered_led(170, "red")
        fill_wrap, self.fill_led = _centered_led(170, "green")
        status_led_row.addWidget(start_wrap)
        status_led_row.addWidget(stop_wrap)
        status_led_row.addWidget(fill_wrap)
        grid.addLayout(status_led_row, 0, 1)

        # --- Colonne 1 : FILL / START / STOP, memes dimensions -------------
        transport_row = QHBoxLayout()
        transport_row.setSpacing(sc(12))
        transport_w, transport_h = _transport_button_size()
        self.fill_btn = LabelButton("FILL", size=(transport_w, CONTROL_HEIGHT), font_size=19)
        self.start_btn = LabelButton("START", size=(transport_w, CONTROL_HEIGHT), font_size=19)
        self.stop_btn = LabelButton("STOP", size=(transport_w, CONTROL_HEIGHT), font_size=19)
        self.fill_btn.setMinimumHeight(transport_h)
        self.start_btn.setMinimumHeight(transport_h)
        self.stop_btn.setMinimumHeight(transport_h)
        self.fill_btn.clicked.connect(self._on_fill_clicked)
        transport_row.addWidget(self.start_btn)
        transport_row.addWidget(self.stop_btn)
        transport_row.addWidget(self.fill_btn)
        # Mutuellement exclusifs, arrangeur arrete par defaut -> STOP enfonce.
        self.transport_group = ButtonGroup([self.start_btn, self.stop_btn], default_index=1)
        self.transport_group.set_on_change(self._on_transport_changed)
        self.stop_led.set_on(True)  # arrangeur arrete par defaut
        grid.addLayout(transport_row, 1, 1, 2, 1)

        layout.addStretch(1)
        layout.addLayout(grid)
        # Espace EXPLICITE (pas un simple stretch partage a parts egales
        # avec celui au-dessus) entre le bas de la grille et le bas du
        # panneau -- voir decision utilisateur "augmente l'espace entre
        # l'afficheur de partie et le bas du rectangle arrondi". S'applique
        # UNIFORMEMENT sous toute la grille (colonne 0 ET colonne 1), donc
        # preserve automatiquement l'alignement du bas de section_display
        # avec le bas de START/STOP/FILL (meme ligne 2 de la grille pour
        # les deux, voir decision utilisateur "garde le bas de l'afficheur
        # de partie aligne avec le bas des boutons").
        layout.addSpacing(sc(40))

        # Contenu entierement statique (jamais affecte par le style choisi),
        # mais verrouille explicitement par securite -- voir la meme logique
        # dans _build_instruments_panel pour le pourquoi.
        frame.setFixedHeight(frame.sizeHint().height())

        # La correction de centrage de section_display (voir showEvent) ne
        # peut PAS se faire ici : ce panneau n'est pas encore integre a la
        # fenetre complete a sa taille finale (resize() par main.py se fait
        # APRES la construction de ArrangerWindow) -- mesurer maintenant
        # donnerait une geometrie provisoire, pas celle reellement affichee.
        self._rhythm_layout = layout

        return frame

    # --- Panneau STYLE (bas gauche) -----------------------------------------

    def _build_style_panel(self) -> QWidget:
        frame = RoundedIvoryFrame()
        layout = QVBoxLayout(frame)
        layout.setContentsMargins(sc(16), sc(14), sc(16), sc(14))
        layout.setSpacing(sc(10))
        layout.addWidget(PlateTitle("STYLE"))
        layout.addSpacing(sc(34))  # descend l'affichage -- de la place en hauteur

        self.family_nav = NavigableDisplay(
            self._families, digits=15, use_dot_matrix=True,
            digit_min_size=DOT_CELL_SIZE, margins=DIGIT_MARGINS, spacing=DIGIT_SPACING,
        )
        self.family_nav.changed.connect(self._on_family_changed)
        layout.addWidget(self.family_nav, 0, Qt.AlignmentFlag.AlignLeft)

        layout.addSpacing(sc(34))  # espace net entre les deux rangees d'afficheurs

        self.style_nav = NavigableDisplay(
            [], digits=15, use_dot_matrix=True,
            digit_min_size=DOT_CELL_SIZE, margins=DIGIT_MARGINS, spacing=DIGIT_SPACING,
        )
        self.style_nav.changed.connect(self._on_style_changed)
        layout.addWidget(self.style_nav, 0, Qt.AlignmentFlag.AlignLeft)

        layout.addSpacing(sc(34))  # meme espacement qu'entre les rangees precedentes

        # CHORD SUST. vit desormais dans le panneau ARRANGER de la page 2
        # (voir _build_page2_arranger_panel) -- decision utilisateur. Seul
        # l'affichage de l'accord detecte reste ici.
        chord_row = QHBoxLayout()
        chord_row.addStretch(1)
        # 12 caracteres : marge confortable pour les accords de jazz complexes
        # ("Dbmaj7#11", tronque si besoin -- voir DotMatrixDisplay.set_text).
        self.chord_display = _make_dot_matrix(12)
        chord_row.addWidget(self.chord_display)
        chord_row.addStretch(1)
        layout.addLayout(chord_row)

        layout.addStretch(1)
        self._style_frame = frame
        return frame

    # --- Panneau INSTRUMENTS (bas droite) -----------------------------------

    def _build_instruments_panel(self) -> QWidget:
        frame = RoundedIvoryFrame()
        outer = QVBoxLayout(frame)
        # Marges laterales reduites par rapport a l'ancienne disposition
        # verticale (etroite, 150px/bouton) : les boutons DRUMS/BASS/OTHERS
        # sont desormais aussi larges que START/STOP/FILL (190px chacun),
        # disposes horizontalement -- voir _InstrumentToggleRow, decision
        # utilisateur. Des marges de 45px de chaque cote ne laisseraient
        # plus assez de place pour les 3 boutons + espacement.
        outer.setContentsMargins(sc(16), sc(14), sc(16), sc(8))
        outer.setSpacing(sc(10))
        outer.addWidget(PlateTitle("INSTRUMENTS"))

        outer.addStretch(1)

        # Disposition HORIZONTALE (pas empilee verticalement comme avant) --
        # voir decision utilisateur. La hauteur ne depend donc plus du
        # NOMBRE de groupes (toujours une seule rangee, jamais plus de 3 --
        # DRUMS/BASS/OTHERS -- voir decisions.md), contrairement a
        # l'ancienne disposition verticale ; on garde neanmoins le meme
        # principe de sonde par simplicite/coherence avec le reste du
        # fichier (voir _build_volume_panel, meme logique).
        self._instruments_layout = QHBoxLayout()
        self._instruments_layout.setSpacing(sc(16))
        self._instruments_layout.addStretch(1)
        outer.addLayout(self._instruments_layout)

        outer.addStretch(1)

        max_groups = max(
            (len(groups) for styles in self._catalog.values()
             for (_id, _name, groups) in styles),
            default=3,
        )
        probe_rows = [_InstrumentToggleRow(f"_probe{i}", [], self.osc)
                      for i in range(max_groups)]
        for row in probe_rows:
            self._instruments_layout.addWidget(row)
        self._instruments_panel_max_height = frame.sizeHint().height()
        for row in probe_rows:
            self._instruments_layout.removeWidget(row)
            row.setParent(None)
            row.deleteLater()

        self._instruments_layout.addStretch(1)

        self._instruments_frame = frame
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
        layout.addWidget(PlateTitle("METRONOME"))

        layout.addStretch(1)
        row = QHBoxLayout()
        row.setSpacing(sc(20))
        row.addStretch(1)
        # METRO 3/4, METRO 4/4, ARRANGER : boutons radio mutuellement
        # exclusifs (voir ButtonGroup), ARRANGER actif par defaut -- meme
        # groupe logique qu'avant son deplacement depuis RYTHME-TEMPO (page
        # 1), seul l'emplacement visuel change. Chacun surmonte d'une LED
        # rouge refletant son etat courant (allumee = enfonce/actif) --
        # voir decision utilisateur.
        metro44_container, self.metro44_led, self.metro44_btn = \
            _labeled_button_with_led("METRO 4/4", "red", width=150)
        metro34_container, self.metro34_led, self.metro34_btn = \
            _labeled_button_with_led("METRO 3/4", "red", width=150)
        arranger_container, self.arranger_led, self.arranger_btn = \
            _labeled_button_with_led("ARRANGER", "red", width=150)
        row.addWidget(metro44_container)
        row.addWidget(metro34_container)
        row.addWidget(arranger_container)
        row.addStretch(1)
        self.mode_group = ButtonGroup(
            [self.metro34_btn, self.metro44_btn, self.arranger_btn],
            default_index=MODE_ARRANGER,
        )
        self.mode_group.set_on_change(self._on_mode_changed)
        # LED synchronisees avec l'etat initial du groupe (ARRANGER actif).
        self._metro_leds = [self.metro34_led, self.metro44_led, self.arranger_led]
        for i, led in enumerate(self._metro_leds):
            led.set_on(i == MODE_ARRANGER)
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
        layout.setContentsMargins(sc(16), sc(20), sc(16), sc(30))
        layout.setSpacing(sc(10))
        layout.addWidget(PlateTitle("ARRANGER"))
        layout.addStretch(1)

        row = QHBoxLayout()
        row.addStretch(1)
        # LED rouge au-dessus, reflete l'etat courant du bouton (allumee =
        # enfonce/actif) -- voir decision utilisateur.
        chord_sustain_container, self.chord_sustain_led, self.chord_sustain_btn = \
            _labeled_button_with_led("CHORD SUST.", "red", width=150)
        self.chord_sustain_btn.clicked.connect(self._on_chord_sustain_clicked)
        row.addWidget(chord_sustain_container)
        row.addStretch(1)
        layout.addLayout(row)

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

        outer.addStretch(1)
        self._volume_layout = QVBoxLayout()
        self._volume_layout.setSpacing(sc(3))
        outer.addLayout(self._volume_layout)

        outer.addStretch(1)
        # Espace supplementaire EXPLICITE au-dessus du potentiometre MASTER
        # (en plus du addStretch ci-dessus, qui absorbe deja l'exces de
        # hauteur venant de la synchronisation avec le panneau ARRANGER --
        # voir __init__) -- garantit un espacement minimal reel, pas
        # seulement ce que le stretch laisse au hasard de la synchronisation
        # de hauteur entre les deux panneaux. Voir decision utilisateur.
        outer.addSpacing(sc(30))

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

    def _on_mode_changed(self, index: int) -> None:
        self._refresh_tempo_display()
        self.beat_leds.clear()
        for i, led in enumerate(self._metro_leds):
            led.set_on(i == index)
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

    def set_current_section(self, text: str) -> None:
        """A appeler par le client OSC quand le moteur signale la section en
        cours (increment futur, voir /arrangeur/status/transport_state deja
        emis cote moteur) -- ex. "MAIN A", "FILL IN AA", "INTRO B",
        "ENDING C", noms tires des marqueurs du fichier .sty d'origine."""
        self.section_display.set_text(text)

    def _on_fill_clicked(self) -> None:
        # Reste enfonce (set_active, PAS le simple retour visuel momentane
        # _pressed_visual lie a pressed/released -- voir LabelButton) tant
        # que le moteur n'a pas confirme etre revenu a une section non-fill
        # (voir _on_engine_transport_state) -- pas juste le temps du clic,
        # qui donnait l'impression que le bouton "remontait" immediatement.
        # Voir decision utilisateur.
        if self.mode_group.current_index() == MODE_ARRANGER:
            self.osc.fill()
            self.fill_btn.set_active(True)
            self.fill_led.set_on(True)

    def _on_chord_sustain_clicked(self) -> None:
        enabled = not self.chord_sustain_btn.is_active()
        self.chord_sustain_btn.set_active(enabled)
        self.chord_sustain_led.set_on(enabled)
        self.osc.set_chord_sustain(enabled)

    def _on_transport_changed(self, index: int) -> None:
        self.start_led.set_on(index == 0)
        self.stop_led.set_on(index == 1)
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
        self.set_current_section(_format_section_label(pattern_id))
        # Le bouton/LED FILL ne se relache que lorsque le moteur confirme
        # etre revenu a une section non-fill -- voir _on_fill_clicked.
        is_fill = pattern_id.startswith("fill")
        self.fill_btn.set_active(is_fill)
        self.fill_led.set_on(is_fill)

    def _on_engine_tempo(self, bpm: float) -> None:
        if self._is_metronome_mode():
            self._metronome_tempo = round(bpm)
        else:
            self._arranger_tempo = round(bpm)
        self._refresh_tempo_display()

    def _on_master_volume_changed(self, value: int) -> None:
        self.osc.set_master_volume(value / 100.0)
