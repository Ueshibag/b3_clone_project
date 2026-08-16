"""
dashboard_ui/main_window.py

Fenêtre principale du dashboard Rythme/Arrangeur (RPi5 #2, écran 7").

Règle transversale de ce fichier : TOUS les boutons du GUI partagent la
même hauteur (CONTROL_HEIGHT), pour une cohérence tactile et visuelle sur
tout l'écran -- voir décision utilisateur.

Le câblage OSC réel (envoi des commandes vers le moteur) est laissé en
callbacks explicites (_on_xxx) pour l'instant -- ce fichier se concentre sur
la validation visuelle du layout ; le branchement OSC est l'étape suivante.
"""

from __future__ import annotations

import json
import logging
from pathlib import Path
from typing import Optional

from PySide6.QtCore import Qt
from PySide6.QtWidgets import QWidget, QVBoxLayout, QHBoxLayout, QGridLayout, QLabel

from .vintage.theme import sc, vintage_font, PAL
from .vintage.common_widgets import PlateTitle, RoundedIvoryFrame, AnthraciteBackground
from .vintage.seven_segment import SevenSegmentDisplay
from .vintage.dot_matrix import DotMatrixDisplay
from .vintage.nav_display import NavigableDisplay
from .vintage.control_buttons import GlyphButton, LabelButton, ButtonGroup
from .vintage.led_indicator import BeatLedRow, LedIndicator
from .vintage.linear_slider import LinearSlider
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


def _format_section_label(pattern_id: str) -> str:
    """"main_a" -> "MAIN A", "fill_aa" -> "FILL IN AA", "intro_b" -> "INTRO B",
    "ending_c" -> "ENDING C" -- convention de nommage des patterns (voir
    docs/specs/spec_bibliotheque_styles.md)."""
    if not pattern_id:
        return ""
    parts = pattern_id.split("_")
    kind = parts[0]
    rest = "".join(parts[1:]).upper()
    labels = {"main": "MAIN", "fill": "FILL IN", "intro": "INTRO", "ending": "ENDING"}
    prefix = labels.get(kind)
    if prefix is None:
        return pattern_id.upper()
    return f"{prefix} {rest}".strip()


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


def _make_dot_matrix(chars: int, glyph_mode: str = "chord") -> DotMatrixDisplay:
    return DotMatrixDisplay(
        chars=chars,
        cell_size=(sc(DOT_CELL_SIZE[0]), sc(DOT_CELL_SIZE[1])),
        margins=tuple(sc(m) for m in DIGIT_MARGINS),
        spacing=sc(DIGIT_SPACING),
        glyph_mode=glyph_mode,
    )


class _InstrumentRow(QWidget):
    """Une ligne Arrangeur/Volume : case à cocher (nom en LabelButton
    bascule) + affichage 7-segments de la valeur + boutons +/-.

    Représente un GROUPE (ex. "OTHERS" = guitare+piano+cordes), pas un seul
    instrument -- toute action sur cette ligne envoie une commande OSC
    distincte par instrument réel du groupe (voir _rebuild_instrument_rows
    et decisions.md : le dashboard n'affiche jamais plus de 3 boutons)."""

    def __init__(self, group_label: str, instruments: list[str], osc_client,
                 initial_volume: int = 80, parent: Optional[QWidget] = None) -> None:
        super().__init__(parent)
        self.group_label = group_label
        self._instruments = instruments  # noms reels (minuscules), pour l'OSC
        self._osc = osc_client
        self._enabled = True
        self._volume = initial_volume

        layout = QHBoxLayout(self)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.setSpacing(sc(6))

        self.toggle_btn = LabelButton(group_label, size=(150, CONTROL_HEIGHT), font_size=13)
        self.toggle_btn.set_active(True)
        self.toggle_btn.clicked.connect(self._on_toggle_clicked)

        self.minus_btn = GlyphButton("minus", size=(CONTROL_HEIGHT, CONTROL_HEIGHT))
        self.display = _make_seven_segment(3)
        self.plus_btn = GlyphButton("plus", size=(CONTROL_HEIGHT, CONTROL_HEIGHT))

        self.minus_btn.clicked.connect(self._on_minus)
        self.plus_btn.clicked.connect(self._on_plus)

        layout.addWidget(self.toggle_btn)
        layout.addStretch(1)
        layout.addWidget(self.minus_btn)
        layout.addWidget(self.display)
        layout.addWidget(self.plus_btn)

        self._refresh()

    def _refresh(self) -> None:
        self.display.set_value(self._volume)

    def _on_toggle_clicked(self) -> None:
        self._enabled = not self._enabled
        self.toggle_btn.set_active(self._enabled)
        for name in self._instruments:
            self._osc.toggle_instrument(name.lower(), self._enabled)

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

        background = AnthraciteBackground(self)
        outer = QVBoxLayout(self)
        outer.setContentsMargins(0, 0, 0, 0)
        outer.addWidget(background)

        content = QVBoxLayout(background)
        content.setContentsMargins(sc(20), sc(10), sc(20), sc(10))
        content.setSpacing(sc(10))

        content.addWidget(self._build_rhythm_panel())

        bottom_row = QHBoxLayout()
        bottom_row.setSpacing(sc(20))
        bottom_row.addWidget(self._build_style_panel(), 1)
        bottom_row.addWidget(self._build_arranger_panel(), 1)
        content.addLayout(bottom_row)

        # STYLE et ARRANGER doivent avoir EXACTEMENT la meme hauteur (hauts
        # et bas alignes) -- on prend le plus grand des deux besoins naturels
        # (ARRANGER, dimensionne pour le pire cas du catalogue) et on
        # l'applique aux deux cadres.
        common_panel_height = max(self._arranger_panel_max_height, self._style_frame.sizeHint().height())
        self._style_frame.setFixedHeight(common_panel_height)
        self._arranger_frame.setFixedHeight(common_panel_height)

        self._instrument_rows: list[_InstrumentRow] = []
        self._on_family_changed(0)  # peuple le sélecteur de style + les instruments
        self._refresh_tempo_display()
        self.set_current_section("")  # rien tant que rien ne joue
        self.chord_display.set_text("")  # rien tant qu'aucun accord detecte

        self.osc.chord_changed.connect(self.chord_display.set_text)
        self.osc.start_listening()

    def closeEvent(self, event) -> None:  # noqa: N802 (override Qt)
        self.osc.stop_listening()
        super().closeEvent(event)

    # --- Panneau RYTHME - TEMPO (pleine largeur, en haut) -------------------

    def _build_rhythm_panel(self) -> QWidget:
        frame = RoundedIvoryFrame()
        layout = QVBoxLayout(frame)
        layout.setContentsMargins(sc(18), sc(14), sc(18), sc(6))
        layout.setSpacing(sc(10))
        layout.addWidget(PlateTitle("RYTHME \u2014 TEMPO"))

        grid = QGridLayout()
        h_spacing = sc(30)
        v_spacing = sc(10)
        grid.setHorizontalSpacing(h_spacing)
        grid.setVerticalSpacing(v_spacing)
        row_h = sc(CONTROL_HEIGHT)

        # --- Colonne 0 : mode radio METRO 3/4 / METRO 4/4 / ARRANGER -------
        # METRO 3/4 sur la ligne du tempo, METRO 4/4 sur celle des LEDs
        # (positions visuelles echangees -- l'ordre logique du groupe radio,
        # ci-dessous, reste inchange).
        self.metro34_btn = LabelButton("METRO 3/4", size=(150, CONTROL_HEIGHT), font_size=13)
        self.metro44_btn = LabelButton("METRO 4/4", size=(150, CONTROL_HEIGHT), font_size=13)
        self.arranger_btn = LabelButton("ARRANGER", size=(150, CONTROL_HEIGHT), font_size=13)
        grid.addWidget(self.metro44_btn, 0, 0)
        grid.addWidget(self.metro34_btn, 1, 0)
        grid.addWidget(self.arranger_btn, 2, 0)
        self.mode_group = ButtonGroup(
            [self.metro34_btn, self.metro44_btn, self.arranger_btn],
            default_index=MODE_ARRANGER,
        )
        self.mode_group.set_on_change(self._on_mode_changed)

        # --- Colonne 1, ligne 0 : LEDs, alignees sur METRO 4/4 --------------
        led_wrap = QHBoxLayout()
        led_wrap.addStretch(1)
        self.beat_leds = BeatLedRow(diameter=24)
        led_wrap.addWidget(self.beat_leds)
        led_wrap.addStretch(1)
        grid.addLayout(led_wrap, 0, 1)

        # --- Colonne 1, ligne 1 : reglage du tempo, aligne sur METRO 3/4 ---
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
        grid.addLayout(tempo_row, 1, 1)

        # --- Colonne 1, ligne 2 : section en cours (INTRO/MAIN/FILL IN/ENDING),
        # alignee sur ARRANGER -- memes dimensions de chiffre que tempo_display
        # (memes DIGIT_MIN_SIZE/MARGINS/SPACING, chiffres a taille fixe donc
        # garantie identique, voir seven_segment.py) --------------------------
        self.section_display = _make_dot_matrix(7, glyph_mode="text")
        section_row = QHBoxLayout()
        section_row.setContentsMargins(0, 0, 0, 0)
        # Decalage mesure empiriquement pour que le CENTRE de section_display
        # tombe exactement sur le centre de tempo_display (pas son bord
        # gauche -- section_display est plus large, 7 chiffres contre 3),
        # sans modifier tempo_row : verifie par mesure directe (mapTo),
        # pas suppose.
        section_row.addSpacing(sc(97))
        section_row.addWidget(self.section_display)
        section_row.addStretch(1)
        grid.addLayout(section_row, 2, 1, alignment=Qt.AlignmentFlag.AlignLeft)

        # --- Colonne 2, ligne 0 : LEDs de statut START/STOP/FILL, centrees
        # sur chaque bouton et alignees avec les 4 LEDs du metronome --------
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
        grid.addLayout(status_led_row, 0, 2)

        # --- Colonne 2 : FILL / START / STOP, memes dimensions, tous alignes
        # de METRO 4/4 a ARRANGER (rangee unique) -- pour eviter tout risque
        # de toucher un autre bouton en declenchant un fill.
        transport_row = QHBoxLayout()
        transport_row.setSpacing(sc(12))
        self.fill_btn = LabelButton("FILL", size=(190, CONTROL_HEIGHT), font_size=19)
        self.start_btn = LabelButton("START", size=(190, CONTROL_HEIGHT), font_size=19)
        self.stop_btn = LabelButton("STOP", size=(190, CONTROL_HEIGHT), font_size=19)
        # Hauteur exacte = METRO 4/4 + espacement + ARRANGER, en pixels reels
        # deja mis a l'echelle (evite un double passage par sc()).
        transport_height_px = 2 * row_h + v_spacing
        self.fill_btn.setMinimumHeight(transport_height_px)
        self.start_btn.setMinimumHeight(transport_height_px)
        self.stop_btn.setMinimumHeight(transport_height_px)
        self.fill_btn.clicked.connect(self._on_fill_clicked)
        self.fill_btn.pressed.connect(lambda: self.fill_led.set_on(True))
        self.fill_btn.released.connect(lambda: self.fill_led.set_on(False))
        transport_row.addWidget(self.start_btn)
        transport_row.addWidget(self.stop_btn)
        transport_row.addWidget(self.fill_btn)
        # Mutuellement exclusifs, arrangeur arrete par defaut -> STOP enfonce.
        self.transport_group = ButtonGroup([self.start_btn, self.stop_btn], default_index=1)
        self.transport_group.set_on_change(self._on_transport_changed)
        self.stop_led.set_on(True)  # arrangeur arrete par defaut
        grid.addLayout(transport_row, 1, 2, 2, 1)

        layout.addStretch(1)
        layout.addLayout(grid)
        layout.addStretch(1)

        # Contenu entierement statique (jamais affecte par le style choisi),
        # mais verrouille explicitement par securite -- voir la meme logique
        # dans _build_arranger_panel pour le pourquoi.
        frame.setFixedHeight(frame.sizeHint().height())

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

        sustain_row = QHBoxLayout()
        sustain_row.addStretch(1)
        # Meme police (13) et meme largeur (150) qu'avant son deplacement --
        # seul le texte est raccourci pour tenir dans le panneau.
        self.chord_sustain_btn = LabelButton("CHORD SUST.", size=(150, CONTROL_HEIGHT), font_size=13)
        self.chord_sustain_btn.clicked.connect(self._on_chord_sustain_clicked)
        sustain_row.addWidget(self.chord_sustain_btn)
        sustain_row.addSpacing(sc(14))
        # 12 caracteres : marge confortable pour les accords de jazz complexes
        # ("Dbmaj7#11", tronque si besoin -- voir DotMatrixDisplay.set_text).
        self.chord_display = _make_dot_matrix(12)
        sustain_row.addWidget(self.chord_display)
        sustain_row.addStretch(1)
        layout.addLayout(sustain_row)

        layout.addStretch(1)
        self._style_frame = frame
        return frame

    # --- Panneau ARRANGER / VOLUME (bas droite) -----------------------------

    def _build_arranger_panel(self) -> QWidget:
        frame = RoundedIvoryFrame()
        outer = QVBoxLayout(frame)
        outer.setContentsMargins(sc(45), sc(8), sc(45), sc(8))
        outer.setSpacing(sc(10))
        outer.addWidget(PlateTitle("ARRANGER \u2014 VOLUME"))

        self._arranger_layout = QVBoxLayout()
        self._arranger_layout.setSpacing(sc(3))
        outer.addLayout(self._arranger_layout)

        outer.addStretch(1)

        master_row = QHBoxLayout()
        master_row.setSpacing(sc(10))
        master_label = QLabel("MASTER")
        master_label.setFont(vintage_font(sc(13)))
        master_label.setStyleSheet(f"color: {PAL.CREAM.name()};")
        self.master_volume = LinearSlider(value=90)
        self.master_volume.changed.connect(self._on_master_volume_changed)
        master_row.addWidget(master_label)
        master_row.addWidget(self.master_volume, 1)
        outer.addLayout(master_row)

        # Hauteur fixe, calculee pour le nombre maximum de GROUPES (jamais
        # plus de 3 : DRUMS/BASS/OTHERS, voir _InstrumentRow) present dans
        # N'IMPORTE QUEL style du catalogue (pas seulement celui affiche
        # actuellement) -- sinon changer de style (donc de nombre de lignes)
        # fait varier la hauteur naturelle de ce panneau, et par ricochet
        # celle des deux autres (tous partagent la meme mise en page globale).
        # Mesuree via une sonde temporaire plutot que calculee a la main a
        # partir des marges/espacements (fragile, difficile a tenir a jour) :
        # on laisse Qt lui-meme dire quelle hauteur le cas le plus charge
        # exige, une fois, puis on verrouille dessus.
        max_groups = max(
            (len(groups) for styles in self._catalog.values()
             for (_id, _name, groups) in styles),
            default=3,
        )
        probe_rows = [_InstrumentRow(f"_probe{i}", [], self.osc, initial_volume=0)
                      for i in range(max_groups)]
        for row in probe_rows:
            self._arranger_layout.addWidget(row)
        self._arranger_panel_max_height = frame.sizeHint().height()
        for row in probe_rows:
            self._arranger_layout.removeWidget(row)
            row.setParent(None)
            row.deleteLater()

        self._arranger_frame = frame
        return frame

    def _rebuild_instrument_rows(self, groups: list[tuple[str, list[str]]]) -> None:
        for row in self._instrument_rows:
            row.setParent(None)
        self._instrument_rows.clear()

        for group_label, instruments in groups:
            row = _InstrumentRow(group_label, instruments, self.osc, initial_volume=80)
            self._arranger_layout.addWidget(row)
            self._instrument_rows.append(row)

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
        if self.mode_group.current_index() == MODE_ARRANGER:
            self.osc.fill()

    def _on_chord_sustain_clicked(self) -> None:
        enabled = not self.chord_sustain_btn.is_active()
        self.chord_sustain_btn.set_active(enabled)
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

    def _on_engine_tempo(self, bpm: float) -> None:
        if self._is_metronome_mode():
            self._metronome_tempo = round(bpm)
        else:
            self._arranger_tempo = round(bpm)
        self._refresh_tempo_display()

    def _on_master_volume_changed(self, value: int) -> None:
        self.osc.set_master_volume(value / 100.0)
