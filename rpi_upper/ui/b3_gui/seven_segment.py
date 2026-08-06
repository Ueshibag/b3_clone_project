"""
b3_gui/seven_segment.py

Hand-drawn 7-segment LED digits (used only for the drawbar-position
readouts now, per request), and the grouped 2+4+3 digit readout with its
flanking-rule caption.
"""

from __future__ import annotations

from typing import Optional

from PySide6.QtCore import Qt, QPointF, QSize
from PySide6.QtGui import QPainter, QColor, QBrush, QLinearGradient, QPolygonF
from PySide6.QtWidgets import QWidget, QFrame, QHBoxLayout, QVBoxLayout, QSizePolicy

from .theme import sc, PAL
from .common_widgets import PlateTitle

# ---------------------------------------------------------------------------
# Seven-segment display
# ---------------------------------------------------------------------------

_SEG_MAP: dict[str, tuple[int, ...]] = {
    "0": (1, 1, 1, 1, 1, 1, 0), "1": (0, 1, 1, 0, 0, 0, 0),
    "2": (1, 1, 0, 1, 1, 0, 1), "3": (1, 1, 1, 1, 0, 0, 1),
    "4": (0, 1, 1, 0, 0, 1, 1), "5": (1, 0, 1, 1, 0, 1, 1),
    "6": (1, 0, 1, 1, 1, 1, 1), "7": (1, 1, 1, 0, 0, 0, 0),
    "8": (1, 1, 1, 1, 1, 1, 1), "9": (1, 1, 1, 1, 0, 1, 1),
    "C": (1, 0, 0, 1, 1, 1, 0),
    "V": (0, 1, 1, 1, 1, 1, 0), "U": (0, 1, 1, 1, 1, 1, 0),
    "-": (0, 0, 0, 0, 0, 0, 1), " ": (0, 0, 0, 0, 0, 0, 0),
    "X": (0, 0, 0, 0, 0, 0, 0),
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
    """A single hand-drawn 7-segment LED digit."""

    def __init__(self, parent: Optional[QWidget] = None,
                 min_size: tuple[int, int] = (28, 50)) -> None:
        super().__init__(parent)
        self._char = " "
        self._min_size = min_size
        self.setMinimumSize(min_size[0], min_size[1])
        self.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Expanding)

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
    """
    A row of N SevenSegmentDigit widgets in a dark bezel, with a subtle
    glossy highlight across the whole panel.

    Provides a ``set()`` method with the same signature as
    ``CTkProgressBar.set()`` (float 0..1) so it's a drop-in replacement for
    the volume / reverb / overdrive progress bars without touching the
    controller, plus ``set_value()`` / ``set_code()`` / ``set_text()`` for
    direct use.
    """

    def __init__(self, digits: int = 2, parent: Optional[QWidget] = None,
                 digit_min_size: tuple[int, int] = (28, 50),
                 margins: tuple[int, int, int, int] = (8, 6, 8, 6),
                 spacing: int = 3) -> None:
        super().__init__(parent)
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

    def set(self, progress: float) -> None:
        """progress in [0.0, 1.0] -> rendered as a 00-99 value."""
        progress = max(0.0, min(1.0, progress))
        self.set_value(round(progress * 99))

    def set_value(self, value: int) -> None:
        value = max(0, min(99, int(value)))
        self.set_text(f"{value:02d}")

    def set_code(self, text: str) -> None:
        """Direct 1-2 char alphanumeric code, e.g. 'C2' or 'V1' (V -> U glyph)."""
        self.set_text(text)

    def set_text(self, text: str) -> None:
        text = text[-len(self._digits):].rjust(len(self._digits))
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


class DrawbarGroupReadout(QWidget):
    """
    9-digit 7-segment drawbar readout split into 3 visual groups (2+4+3
    digits) with a small gap between groups, and a flanking-rule caption
    ('UPPER'/'LOWER', same size as the Volume/Reverb/Overdrive labels)
    above, to make clear the caption covers all 9 digits below it.
    """

    _GROUP_SIZES = (2, 4, 3)

    def __init__(self, caption: str, parent: Optional[QWidget] = None) -> None:
        super().__init__(parent)
        outer = QVBoxLayout(self)
        outer.setContentsMargins(0, 0, 0, 0)
        outer.setSpacing(sc(6))

        outer.addWidget(PlateTitle(caption, font_size=20))

        row = QHBoxLayout()
        row.setSpacing(sc(14))  # gap between the 3 groups
        self._groups: list[SevenSegmentDisplay] = []
        for size in self._GROUP_SIZES:
            disp = SevenSegmentDisplay(
                digits=size, digit_min_size=(sc(20), sc(36)),
                margins=(sc(5), sc(4), sc(5), sc(4)), spacing=sc(3),
            )
            self._groups.append(disp)
            row.addWidget(disp)
        outer.addLayout(row)

    def set_text(self, text9: str) -> None:
        text9 = text9[-9:].rjust(9)
        idx = 0
        for disp, size in zip(self._groups, self._GROUP_SIZES):
            disp.set_text(text9[idx:idx + size])
            idx += size
