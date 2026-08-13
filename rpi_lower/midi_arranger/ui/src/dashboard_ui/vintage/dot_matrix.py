"""
dashboard_ui/vintage/dot_matrix.py

Afficheur matriciel à points (5x7 par caractère), même esthétique rouge
lumineuse que seven_segment.py, mais alphabet complet -- y compris les
symboles absents du 7-segments (#, /, b pour bémol) nécessaires pour
afficher des noms d'accords ("Dm7/G", "F#7"...).

Aperçu/comparaison uniquement pour l'instant -- pas encore intégré à
main_window.py.
"""

from __future__ import annotations

from typing import Optional

from PySide6.QtCore import Qt, QPointF, QSize
from PySide6.QtGui import QPainter, QColor, QBrush, QLinearGradient
from PySide6.QtWidgets import QWidget, QFrame, QHBoxLayout, QSizePolicy

from .theme import PAL

# ---------------------------------------------------------------------------
# Police 5x7 (5 colonnes x 7 lignes par caractère). '1'=point allume.
# Couvre A-Z, 0-9, espace, et les symboles utiles aux accords/noms de style.
# ---------------------------------------------------------------------------
_FONT_5X7: dict[str, tuple[str, ...]] = {
    "A": ("01110", "10001", "10001", "11111", "10001", "10001", "10001"),
    "B": ("11110", "10001", "10001", "11110", "10001", "10001", "11110"),
    "C": ("01111", "10000", "10000", "10000", "10000", "10000", "01111"),
    "D": ("11110", "10001", "10001", "10001", "10001", "10001", "11110"),
    "E": ("11111", "10000", "10000", "11110", "10000", "10000", "11111"),
    "F": ("11111", "10000", "10000", "11110", "10000", "10000", "10000"),
    "G": ("01111", "10000", "10000", "10011", "10001", "10001", "01111"),
    "H": ("10001", "10001", "10001", "11111", "10001", "10001", "10001"),
    "I": ("01110", "00100", "00100", "00100", "00100", "00100", "01110"),
    "J": ("00111", "00010", "00010", "00010", "00010", "10010", "01100"),
    "K": ("10001", "10010", "10100", "11000", "10100", "10010", "10001"),
    "L": ("10000", "10000", "10000", "10000", "10000", "10000", "11111"),
    "M": ("10001", "11011", "10101", "10101", "10001", "10001", "10001"),
    "N": ("10001", "11001", "10101", "10101", "10011", "10001", "10001"),
    "O": ("01110", "10001", "10001", "10001", "10001", "10001", "01110"),
    "P": ("11110", "10001", "10001", "11110", "10000", "10000", "10000"),
    "Q": ("01110", "10001", "10001", "10001", "10101", "10010", "01101"),
    "R": ("11110", "10001", "10001", "11110", "10100", "10010", "10001"),
    "S": ("01111", "10000", "10000", "01110", "00001", "00001", "11110"),
    "T": ("11111", "00100", "00100", "00100", "00100", "00100", "00100"),
    "U": ("10001", "10001", "10001", "10001", "10001", "10001", "01110"),
    "V": ("10001", "10001", "10001", "10001", "10001", "01010", "00100"),
    "W": ("10001", "10001", "10001", "10101", "10101", "10101", "01010"),
    "X": ("10001", "10001", "01010", "00100", "01010", "10001", "10001"),
    "Y": ("10001", "10001", "01010", "00100", "00100", "00100", "00100"),
    "Z": ("11111", "00001", "00010", "00100", "01000", "10000", "11111"),
    "0": ("01110", "10001", "10011", "10101", "11001", "10001", "01110"),
    "1": ("00100", "01100", "00100", "00100", "00100", "00100", "01110"),
    "2": ("01110", "10001", "00001", "00010", "00100", "01000", "11111"),
    "3": ("11111", "00010", "00100", "00010", "00001", "10001", "01110"),
    "4": ("00010", "00110", "01010", "10010", "11111", "00010", "00010"),
    "5": ("11111", "10000", "11110", "00001", "00001", "10001", "01110"),
    "6": ("00110", "01000", "10000", "11110", "10001", "10001", "01110"),
    "7": ("11111", "00001", "00010", "00100", "01000", "01000", "01000"),
    "8": ("01110", "10001", "10001", "01110", "10001", "10001", "01110"),
    "9": ("01110", "10001", "10001", "01111", "00001", "00010", "01100"),
    " ": ("00000", "00000", "00000", "00000", "00000", "00000", "00000"),
    "#": ("01010", "01010", "11111", "01010", "11111", "01010", "01010"),
    "/": ("00001", "00010", "00010", "00100", "01000", "01000", "10000"),
    "B_FLAT": ("10000", "10000", "10110", "11001", "10001", "10001", "11110"),  # 'b' de bemol
    # 'm' minuscule = accord MINEUR (ex. "Cm", "Cm7") -- doit rester visuellement
    # distinct du 'M' majuscule (voir set_char : sans ce glyphe dédié, la mise en
    # majuscule générale transformait "Cm" en "CM", rendant un DO mineur
    # indiscernable d'un DO majeur à l'écran). Forme "m" classique en 5x7,
    # cantonnée à la moitié basse de la cellule comme une minuscule réelle.
    "M_MIN": ("00000", "00000", "11010", "10101", "10101", "10101", "10101"),
    # 'a' et 'j' minuscules -- nécessaires pour afficher "maj7" (accord majeur
    # à 7e majeure, ex. "Cmaj7") en minuscules comme la convention l'exige,
    # plutôt qu'en majuscules mélangées avec le 'm' déjà en minuscule
    # (ex. "CmAJ7", résultat visuellement incohérent). Même principe que
    # M_MIN et B_FLAT ci-dessus : glyphes cantonnés à la moitié basse de la
    # cellule, distincts des 'A' et 'J' majuscules (utilisés tels quels comme
    # noms de notes, ex. racine "A", "A#").
    "A_MIN": ("00000", "00000", "01110", "00001", "01111", "10001", "01111"),
    "J_MIN": ("00000", "00000", "00010", "00000", "00010", "10010", "01100"),
    # Complètent la casse minuscule cohérente pour "add9", "aug", "dim7" et
    # "sus4"/"7sus4" (demande utilisateur suite à "add9"/"aug" laissés
    # incohérents par le premier lot de glyphes minuscules ci-dessus). Même
    # principe : cantonnés à la moitié basse de la cellule.
    "D_MIN": ("00000", "00000", "00001", "00001", "01111", "10001", "01111"),
    "G_MIN": ("00000", "00000", "01111", "10001", "01111", "00001", "01110"),
    "U_MIN": ("00000", "00000", "00000", "10001", "10001", "10001", "01111"),
    "I_MIN": ("00000", "00000", "00100", "00000", "00100", "00100", "00100"),
    "S_MIN": ("00000", "00000", "01111", "10000", "01110", "00001", "11110"),
    "-": ("00000", "00000", "00000", "11111", "00000", "00000", "00000"),
    "&": ("01100", "10010", "10010", "01100", "10101", "10010", "01101"),
    ".": ("00000", "00000", "00000", "00000", "00000", "00110", "00110"),
}

_COLS, _ROWS = 5, 7


class DotMatrixChar(QWidget):
    """Un caractère en matrice de points 5x7."""

    def __init__(self, parent: Optional[QWidget] = None,
                 cell_size: tuple[int, int] = (26, 36)) -> None:
        super().__init__(parent)
        self._char = " "
        self.setFixedSize(cell_size[0], cell_size[1])
        self.setSizePolicy(QSizePolicy.Policy.Fixed, QSizePolicy.Policy.Fixed)

    def set_char(self, ch: str) -> None:
        # 'b' minuscule = symbole bemol (accords, ex. "Bb7"), 'm'/'a'/'j'/'d'/
        # 'g'/'u'/'i'/'s' minuscules = suffixes d'accord affichés en
        # minuscules par convention ("Cm", "Cmaj7", "Cadd9", "Caug", "Cdim7",
        # "Csus4") -- tous doivent être testés AVANT la mise en majuscule
        # générale, sinon on obtient un mélange incohérent (ex. "CmAJ7" avant
        # correctif). Voir _FONT_5X7 : glyphes B_FLAT, M_MIN, A_MIN, J_MIN,
        # D_MIN, G_MIN, U_MIN, I_MIN, S_MIN.
        special = {
            "b": "B_FLAT", "m": "M_MIN", "a": "A_MIN", "j": "J_MIN",
            "d": "D_MIN", "g": "G_MIN", "u": "U_MIN", "i": "I_MIN", "s": "S_MIN",
        }
        key = special.get(ch, ch.upper())
        if key not in _FONT_5X7:
            key = " "
        if key != self._char:
            self._char = key
            self.update()

    def sizeHint(self) -> QSize:  # noqa: N802
        return self.size()

    def paintEvent(self, event) -> None:  # noqa: N802
        painter = QPainter(self)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)

        pattern = _FONT_5X7.get(self._char, _FONT_5X7[" "])
        margin_x = self.width() * 0.12
        margin_y = self.height() * 0.08
        cell_w = (self.width() - 2 * margin_x) / _COLS
        cell_h = (self.height() - 2 * margin_y) / _ROWS
        dot_r = min(cell_w, cell_h) * 0.38

        for row in range(_ROWS):
            for col in range(_COLS):
                on = pattern[row][col] == "1"
                cx = margin_x + col * cell_w + cell_w / 2
                cy = margin_y + row * cell_h + cell_h / 2
                if on:
                    painter.setPen(Qt.PenStyle.NoPen)
                    painter.setBrush(QBrush(PAL.LED_RED_GLOW))
                    painter.drawEllipse(QPointF(cx, cy), dot_r * 1.7, dot_r * 1.7)
                    painter.setBrush(QBrush(PAL.LED_RED_ON))
                    painter.drawEllipse(QPointF(cx, cy), dot_r, dot_r)
                else:
                    painter.setPen(Qt.PenStyle.NoPen)
                    painter.setBrush(QBrush(PAL.LED_RED_OFF))
                    painter.drawEllipse(QPointF(cx, cy), dot_r * 0.85, dot_r * 0.85)


class DotMatrixDisplay(QFrame):
    """Rangée de N DotMatrixChar dans un boitier sombre -- meme habillage
    (bezel, reflet) que SevenSegmentDisplay, API set_text() compatible."""

    def __init__(self, chars: int = 10, parent: Optional[QWidget] = None,
                 cell_size: tuple[int, int] = (26, 36),
                 margins: tuple[int, int, int, int] = (8, 6, 8, 6),
                 spacing: int = 4) -> None:
        super().__init__(parent)
        self._chars: list[DotMatrixChar] = []
        self.setFrameShape(QFrame.Shape.NoFrame)
        self.setStyleSheet(f"background-color: {PAL.LED_BEZEL.name()}; border-radius: 6px;")
        self.setSizePolicy(QSizePolicy.Policy.Fixed, QSizePolicy.Policy.Fixed)
        layout = QHBoxLayout(self)
        layout.setContentsMargins(*margins)
        layout.setSpacing(spacing)
        for _ in range(chars):
            c = DotMatrixChar(self, cell_size=cell_size)
            self._chars.append(c)
            layout.addWidget(c)

    def set_text(self, text: str) -> None:
        text = text[: len(self._chars)].ljust(len(self._chars))
        for widget, ch in zip(self._chars, text):
            widget.set_char(ch)

    def paintEvent(self, event) -> None:  # noqa: N802
        super().paintEvent(event)
        painter = QPainter(self)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
        grad = QLinearGradient(0, 0, self.width(), self.height())
        grad.setColorAt(0.0, QColor(255, 255, 255, 22))
        grad.setColorAt(0.35, QColor(255, 255, 255, 4))
        grad.setColorAt(0.5, QColor(255, 255, 255, 0))
        painter.setPen(Qt.PenStyle.NoPen)
        painter.setBrush(QBrush(grad))
        painter.drawRoundedRect(self.rect(), 6, 6)
