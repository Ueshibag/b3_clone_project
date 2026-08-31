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
    # --- Alphabet minuscule complet (mode "text", voir plus bas) -----------
    # Cantonné à la moitié basse de la cellule (lignes 0-1 vides), comme une
    # vraie minuscule sur un afficheur alphanumérique. Utilisé pour le texte
    # libre (noms de famille/style, ex. "Blues & Soul", "Barry Disco") --
    # PAS pour les accords, qui utilisent le mode "chord" plus restreint
    # ci-dessous (où 'b' reste le symbole bémol, pas la lettre 'b').
    "A_MIN": ("00000", "00000", "01110", "00001", "01111", "10001", "01111"),
    "B_MIN": ("00000", "10000", "10000", "11110", "10001", "10001", "11110"),
    "C_MIN": ("00000", "00000", "01111", "10000", "10000", "10000", "01111"),
    "D_MIN": ("00000", "00000", "00001", "00001", "01111", "10001", "01111"),
    "E_MIN": ("00000", "00000", "01110", "11111", "10000", "10000", "01111"),
    "F_MIN": ("00000", "00110", "01000", "11110", "01000", "01000", "01000"),
    "G_MIN": ("00000", "00000", "01111", "10001", "01111", "00001", "01110"),
    "H_MIN": ("00000", "10000", "10000", "11110", "10001", "10001", "10001"),
    "I_MIN": ("00000", "00000", "00100", "00000", "00100", "00100", "00100"),
    # J_MIN : hampe continue sur 4 lignes (2 à 5) + volute en ligne 6, soit
    # 5 lignes de hauteur totale -- voir set_char, avant cette révision la
    # hampe était interrompue (une ligne vide au milieu), donc peu lisible.
    # J_MIN : point (tittre) à la 7e ligne (comptée de bas en haut, même
    # hauteur que la barre supérieure du "7" et que le glyphe "." autonome
    # ci-dessous), séparé de la hampe par une ligne vide -- même principe que
    # le point du I_MIN ci-dessus. Hampe continue de la 5e à la 2e ligne (4
    # lignes) + volute en ligne 1.
    "J_MIN": ("00010", "00000", "00010", "00010", "00010", "00010", "01100"),
    "K_MIN": ("00000", "10000", "10010", "11100", "10010", "10010", "10001"),
    "L_MIN": ("00000", "11000", "01000", "01000", "01000", "01000", "01110"),
    "M_MIN": ("00000", "00000", "11010", "10101", "10101", "10101", "10101"),
    "N_MIN": ("00000", "00000", "11110", "10001", "10001", "10001", "10001"),
    "O_MIN": ("00000", "00000", "01110", "10001", "10001", "10001", "01110"),
    "P_MIN": ("00000", "00000", "11110", "10001", "10001", "11110", "10000"),
    "Q_MIN": ("00000", "00000", "01111", "10001", "10001", "01111", "00001"),
    "R_MIN": ("00000", "00000", "10110", "11000", "10000", "10000", "10000"),
    "S_MIN": ("00000", "00000", "01111", "10000", "01110", "00001", "11110"),
    "T_MIN": ("00000", "01000", "11100", "01000", "01000", "01000", "00110"),
    "U_MIN": ("00000", "00000", "00000", "10001", "10001", "10001", "01111"),
    "V_MIN": ("00000", "00000", "10001", "10001", "10001", "01010", "00100"),
    "W_MIN": ("00000", "00000", "10001", "10001", "10101", "10101", "01010"),
    "X_MIN": ("00000", "00000", "10001", "10001", "01010", "01010", "10001"),
    "Y_MIN": ("00000", "00000", "10001", "10001", "10001", "01111", "00001"),
    "Z_MIN": ("00000", "00000", "11111", "00010", "00100", "01000", "11111"),
    "-": ("00000", "00000", "00000", "11111", "00000", "00000", "00000"),
    "&": ("01100", "10010", "10010", "01100", "10101", "10010", "01101"),
    # Point placé en haut de la cellule (même hauteur que la barre horizontale
    # supérieure du "7", soit la 7e ligne en comptant de bas en haut) pour ne
    # pas chevaucher la hampe du J_MIN, qui s'arrête à la 5e ligne (comptée
    # de bas en haut également, soit l'index 2 ci-dessus).
    ".": ("00110", "00000", "00000", "00000", "00000", "00000", "00000"),
}

_COLS, _ROWS = 5, 7

# Mode "chord" (accords) : 'b' minuscule = symbole bémol (ex. "Bb7"), pas la
# lettre 'b' -- seul un sous-ensemble de lettres (celles qui apparaissent
# dans les suffixes d'accord : "maj7", "add9", "aug", "dim7", "sus4") a un
# glyphe minuscule dédié, le reste est mis en majuscule.
_CHORD_SPECIAL: dict[str, str] = {
    "b": "B_FLAT", "m": "M_MIN", "a": "A_MIN", "j": "J_MIN",
    "d": "D_MIN", "g": "G_MIN", "u": "U_MIN", "i": "I_MIN", "s": "S_MIN",
}

# Mode "text" (texte libre : noms de famille/style, ex. "Blues & Soul",
# "Barry Disco") : alphabet minuscule complet, y compris 'b' comme vraie
# lettre (B_MIN, distinct du bémol B_FLAT réservé au mode "chord" -- les deux
# ne peuvent pas cohabiter sous la même touche 'b', d'où la séparation des
# deux modes plutôt qu'un unique dictionnaire partagé).
_TEXT_SPECIAL: dict[str, str] = {c: f"{c.upper()}_MIN" for c in "abcdefghijklmnopqrstuvwxyz"}


class DotMatrixChar(QWidget):
    """Un caractère en matrice de points 5x7."""

    def __init__(self, parent: Optional[QWidget] = None,
                 cell_size: tuple[int, int] = (26, 36),
                 glyph_mode: str = "chord") -> None:
        super().__init__(parent)
        self._char = " "
        self._glyph_mode = glyph_mode
        self.setFixedSize(cell_size[0], cell_size[1])
        self.setSizePolicy(QSizePolicy.Policy.Fixed, QSizePolicy.Policy.Fixed)

    def set_char(self, ch: str) -> None:
        # Voir _CHORD_SPECIAL / _TEXT_SPECIAL ci-dessus : la résolution des
        # minuscules dépend du mode (accord vs texte libre), car 'b' n'a pas
        # le même sens dans les deux (bémol vs lettre).
        special = _TEXT_SPECIAL if self._glyph_mode == "text" else _CHORD_SPECIAL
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
                 spacing: int = 4, glyph_mode: str = "chord") -> None:
        super().__init__(parent)
        self._chars: list[DotMatrixChar] = []
        self.setFrameShape(QFrame.Shape.NoFrame)
        self.setStyleSheet(f"background-color: {PAL.LED_BEZEL.name()}; border-radius: 6px;")
        self.setSizePolicy(QSizePolicy.Policy.Fixed, QSizePolicy.Policy.Fixed)
        layout = QHBoxLayout(self)
        layout.setContentsMargins(*margins)
        layout.setSpacing(spacing)
        for _ in range(chars):
            c = DotMatrixChar(self, cell_size=cell_size, glyph_mode=glyph_mode)
            self._chars.append(c)
            layout.addWidget(c)

        # QSizePolicy.Policy.Fixed seul ne suffit pas a empecher Qt
        # d'agrandir ce cadre au-dela de sa taille naturelle si le layout
        # englobant lui laisse de l'espace vertical disponible (meme bug
        # racine que LinearSlider, voir historique) -- fige explicitement
        # la hauteur, calculee maintenant que tous les caracteres sont
        # ajoutes (sizeHint() la reflete correctement a ce stade).
        self.setFixedHeight(self.sizeHint().height())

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
