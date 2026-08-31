"""
dashboard_ui/vintage/seven_segment.py

7-segment LED display -- étendu par rapport à b3_gui/seven_segment.py avec
un alphabet plus complet (lettres A-Z approximées sur 7 segments), car ce
dashboard doit afficher des noms de familles/styles ("BLUES SOUL", "BARRY
DISCO"...), pas seulement des valeurs numériques comme les drawbars.

Certaines lettres n'ont pas de forme fidèle à 7 segments (M, W, K, X...) et
sont rendues par leur meilleure approximation ou un tiret ; c'est une
limitation inhérente au format, pas un bug.
"""

from __future__ import annotations

from typing import Optional

from PySide6.QtCore import Qt, QPointF, QSize
from PySide6.QtGui import QPainter, QColor, QBrush, QLinearGradient, QPolygonF
from PySide6.QtWidgets import QWidget, QFrame, QHBoxLayout, QSizePolicy

from .theme import PAL

# ---------------------------------------------------------------------------
# Table des segments (ordre a,b,c,d,e,f,g -- voir schema ASCII ci-dessous)
#
#      aaa
#     f   b
#     f   b
#      ggg
#     e   c
#     e   c
#      ddd
# ---------------------------------------------------------------------------
_SEG_MAP: dict[str, tuple[int, ...]] = {
    "0": (1, 1, 1, 1, 1, 1, 0), "1": (0, 1, 1, 0, 0, 0, 0),
    "2": (1, 1, 0, 1, 1, 0, 1), "3": (1, 1, 1, 1, 0, 0, 1),
    "4": (0, 1, 1, 0, 0, 1, 1), "5": (1, 0, 1, 1, 0, 1, 1),
    "6": (1, 0, 1, 1, 1, 1, 1), "7": (1, 1, 1, 0, 0, 0, 0),
    "8": (1, 1, 1, 1, 1, 1, 1), "9": (1, 1, 1, 1, 0, 1, 1),
    "-": (0, 0, 0, 0, 0, 0, 1), " ": (0, 0, 0, 0, 0, 0, 0),
    # Alphabet (approximation 7-segments -- voir docstring du module)
    "A": (1, 1, 1, 0, 1, 1, 1), "B": (0, 0, 1, 1, 1, 1, 1),
    "C": (1, 0, 0, 1, 1, 1, 0), "D": (0, 1, 1, 1, 1, 0, 1),
    "E": (1, 0, 0, 1, 1, 1, 1), "F": (1, 0, 0, 0, 1, 1, 1),
    "G": (1, 0, 1, 1, 1, 1, 0), "H": (0, 1, 1, 0, 1, 1, 1),
    "I": (0, 0, 0, 0, 1, 1, 0), "J": (0, 1, 1, 1, 0, 0, 0),
    "L": (0, 0, 0, 1, 1, 1, 0), "N": (0, 0, 1, 0, 1, 0, 1),
    "O": (1, 1, 1, 1, 1, 1, 0), "P": (1, 1, 0, 0, 1, 1, 1),
    "R": (0, 0, 0, 0, 1, 0, 1), "S": (1, 0, 1, 1, 0, 1, 1),
    "T": (0, 0, 0, 1, 1, 1, 1), "U": (0, 1, 1, 1, 1, 1, 0),
    "V": (0, 1, 1, 1, 1, 1, 0), "Y": (0, 1, 1, 1, 0, 1, 1),
    "Z": (1, 1, 0, 1, 1, 0, 1),
    "M": (1, 1, 1, 0, 1, 1, 0),  # approximation : barre du haut + deux montants pleins
    "X": (0, 0, 0, 0, 0, 0, 0),  # pas de forme fidèle -- blanc plutôt que trompeur
}

_GRID_W, _GRID_H = 100.0, 180.0
_THICK = 16.0


def _hseg(x1: float, y: float, x2: float, t: float = _THICK) -> QPolygonF:
    h = t / 2
    return QPolygonF([
        QPointF(x1, y), QPointF(x1 + h, y - h), QPointF(x2 - h, y - h),
        QPointF(x2, y), QPointF(x2 - h, y + h), QPointF(x1 + h, y + h),
    ])


def _vseg(x: float, y1: float, y2: float, t: float = _THICK) -> QPolygonF:
    h = t / 2
    return QPolygonF([
        QPointF(x, y1), QPointF(x + h, y1 + h), QPointF(x + h, y2 - h),
        QPointF(x, y2), QPointF(x - h, y2 - h), QPointF(x - h, y1 + h),
    ])


def _build_segment_polygons() -> tuple[QPolygonF, ...]:
    a = _hseg(26, 10, 74)
    g = _hseg(26, 90, 74)
    d = _hseg(26, 170, 74)
    f = _vseg(18, 14, 86)
    b = _vseg(82, 14, 86)
    e = _vseg(18, 94, 166)
    c = _vseg(82, 94, 166)
    return (a, b, c, d, e, f, g)


_SEGMENT_POLYS = _build_segment_polygons()


class SevenSegmentDigit(QWidget):
    """Un digit 7-segments dessiné à la main (voir _SEG_MAP pour les
    caractères supportés)."""

    def __init__(self, parent: Optional[QWidget] = None,
                 min_size: tuple[int, int] = (28, 50)) -> None:
        super().__init__(parent)
        self._char = " "
        self._min_size = min_size
        # Taille FIXE (pas Expanding) : garantit que tous les afficheurs
        # 7-segments de l'application rendent leurs chiffres à une taille
        # identique et prévisible, plutôt que de s'étirer différemment selon
        # l'espace que la mise en page leur laisse (ce qui rendait
        # tempo_display et section_display visuellement incohérents).
        self.setFixedSize(min_size[0], min_size[1])
        self.setSizePolicy(QSizePolicy.Policy.Fixed, QSizePolicy.Policy.Fixed)

    def set_char(self, ch: str) -> None:
        ch = ch.upper()
        if ch not in _SEG_MAP:
            ch = " "
        if ch != self._char:
            self._char = ch
            self.update()

    def sizeHint(self) -> QSize:  # noqa: N802
        return QSize(self._min_size[0], self._min_size[1])

    def paintEvent(self, event) -> None:  # noqa: N802
        painter = QPainter(self)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)

        sx = self.width() / _GRID_W
        sy = self.height() / _GRID_H
        s = min(sx, sy)
        ox = (self.width() - _GRID_W * s) / 2
        oy = (self.height() - _GRID_H * s) / 2
        painter.translate(ox, oy)
        painter.scale(s, s)

        pattern = _SEG_MAP.get(self._char, _SEG_MAP[" "])
        for on, poly in zip(pattern, _SEGMENT_POLYS):
            if on:
                painter.setPen(Qt.PenStyle.NoPen)
                painter.setBrush(QBrush(PAL.LED_RED_GLOW))
                painter.drawPolygon(poly)
                painter.setBrush(QBrush(PAL.LED_RED_ON))
                painter.drawPolygon(poly)
            else:
                painter.setPen(Qt.PenStyle.NoPen)
                painter.setBrush(QBrush(PAL.LED_RED_OFF))
                painter.drawPolygon(poly)


class SevenSegmentDisplay(QFrame):
    """Une rangée de N SevenSegmentDigit dans un boîtier sombre, avec un
    léger reflet vitré -- fournit set_text()/set_value() et set() (0..1,
    compatibilité avec l'API des jauges existantes)."""

    def __init__(self, digits: int = 2, parent: Optional[QWidget] = None,
                 digit_min_size: tuple[int, int] = (28, 50),
                 margins: tuple[int, int, int, int] = (8, 6, 8, 6),
                 spacing: int = 3) -> None:
        super().__init__(parent)
        # Taille FIXE du cadre lui-meme (pas seulement des chiffres qu'il
        # contient) : sans ca, le cadre peut s'etirer au-dela de sa taille
        # naturelle si la mise en page environnante lui laisse de la place,
        # rendant deux afficheurs pourtant configures a l'identique visuellement
        # différents (c'est ce qui causait l'incohérence tempo/section).
        self.setSizePolicy(QSizePolicy.Policy.Fixed, QSizePolicy.Policy.Fixed)
        self._digits: list[SevenSegmentDigit] = []
        self.setFrameShape(QFrame.Shape.NoFrame)
        self.setStyleSheet(
            f"background-color: {PAL.LED_BEZEL.name()}; border-radius: 6px;"
        )
        layout = QHBoxLayout(self)
        layout.setContentsMargins(margins[0], margins[1], margins[2], margins[3])
        layout.setSpacing(spacing)
        for _ in range(digits):
            d = SevenSegmentDigit(self, min_size=digit_min_size)
            self._digits.append(d)
            layout.addWidget(d)

        # QSizePolicy.Policy.Fixed seul ne suffit pas a empecher Qt
        # d'agrandir ce cadre au-dela de sa taille naturelle si le layout
        # englobant lui laisse de l'espace vertical disponible (constate
        # dans _InstrumentVolumeRow : hauteur reelle de 480px au lieu des
        # ~64px attendus, memes symptomes que le bug deja rencontre sur
        # LinearSlider) -- fige explicitement la hauteur, calculee
        # maintenant que tous les chiffres sont ajoutes (sizeHint() la
        # reflete correctement a ce stade).
        self.setFixedHeight(self.sizeHint().height())

    def set(self, progress: float) -> None:
        progress = max(0.0, min(1.0, progress))
        self.set_value(round(progress * 99))

    def set_value(self, value: int) -> None:
        n = len(self._digits)
        max_val = 10 ** n - 1
        value = max(0, min(max_val, int(value)))
        self.set_text(str(value).rjust(n, "0"))

    def set_text(self, text: str) -> None:
        # Texte plus long que le nombre de digits : tronque (l'appelant doit
        # gérer le défilement/l'abréviation en amont si besoin, voir
        # nav_display.py pour les noms de style).
        text = text[: len(self._digits)].ljust(len(self._digits))
        for d, ch in zip(self._digits, text):
            d.set_char(ch)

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
