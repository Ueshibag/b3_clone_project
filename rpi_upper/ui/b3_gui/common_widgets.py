"""
b3_gui/common_widgets.py

Small, general-purpose widgets reused across the dashboard: the
flanking-rule section title, the ivory rounded-rect group frame, and the
procedurally-painted anthracite satin background.
"""

from __future__ import annotations

from typing import Optional

from PySide6.QtCore import Qt, QRectF
from PySide6.QtGui import QPainter, QColor, QPen, QBrush, QLinearGradient, QPixmap
from PySide6.QtWidgets import QWidget, QHBoxLayout, QFrame, QLabel

from .theme import sc, vintage_font, PAL


class PlateTitle(QWidget):
    """A section title flanked by thin horizontal rules, engraved-nameplate
    style (e.g. 'UPPER PRESETS' between two brass lines)."""

    def __init__(self, text: str, font_size: int = 17, parent: Optional[QWidget] = None) -> None:
        super().__init__(parent)
        layout = QHBoxLayout(self)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.setSpacing(sc(12))

        line_style = f"background-color: {PAL.BRASS_DARK.name()}; border: none; max-height: 1px; min-height: 1px;"
        rule_l = QFrame()
        rule_l.setMinimumWidth(sc(20))
        rule_l.setStyleSheet(line_style)
        rule_r = QFrame()
        rule_r.setMinimumWidth(sc(20))
        rule_r.setStyleSheet(line_style)

        label = QLabel(text)
        label.setFont(vintage_font(sc(font_size), tracking=145))
        label.setStyleSheet(f"color: {PAL.CREAM.name()};")

        layout.addWidget(rule_l, 1)
        layout.addWidget(label, 0)
        layout.addWidget(rule_r, 1)


class RoundedIvoryFrame(QWidget):
    """
    A thin ivory rounded-rect outline drawn directly with QPainter (same
    antialiased pen style as the preset buttons' own border) -- used instead
    of a QFrame + stylesheet border, because QLabel is itself a QFrame
    subclass in Qt: a stylesheet rule targeting "QFrame" cascades down to
    every child QLabel too (each one growing its own border), and the
    stylesheet renderer's border also looks visibly heavier than the
    antialiased QPainter pen used elsewhere in this file. Painting the
    border ourselves avoids both problems and guarantees the two group
    frames in the UI look pixel-identical in weight.
    """

    def __init__(self, parent: Optional[QWidget] = None) -> None:
        super().__init__(parent)

    def paintEvent(self, event) -> None:  # noqa: N802
        painter = QPainter(self)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
        rect = QRectF(self.rect()).adjusted(1.5, 1.5, -1.5, -1.5)
        painter.setPen(QPen(PAL.CREAM, 1.6))
        painter.setBrush(Qt.BrushStyle.NoBrush)
        painter.drawRoundedRect(rect, sc(10), sc(10))


# ---------------------------------------------------------------------------
# Anthracite satin background
# ---------------------------------------------------------------------------

def paint_anthracite_satin(painter: QPainter, rect: QRectF, seed: int = 7) -> None:
    """
    Paints a dark anthracite satin-metal texture into *rect*: a soft
    diagonal gradient plus a subtle sheen sweep. No visible streaks/fibres.
    """
    w, h = rect.width(), rect.height()

    grad = QLinearGradient(0, 0, w, h)
    grad.setColorAt(0.0, PAL.ANTHRACITE_LIGHT)
    grad.setColorAt(0.5, PAL.ANTHRACITE_MID)
    grad.setColorAt(1.0, PAL.ANTHRACITE_DARK)
    painter.fillRect(rect, QBrush(grad))

    painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
    sheen = QLinearGradient(0, 0, w, h)
    sheen.setColorAt(0.30, QColor(255, 255, 255, 0))
    sheen.setColorAt(0.45, QColor(255, 255, 255, 10))
    sheen.setColorAt(0.55, QColor(255, 255, 255, 0))
    painter.setPen(Qt.PenStyle.NoPen)
    painter.setBrush(QBrush(sheen))
    painter.drawRect(rect)


class AnthraciteBackground(QWidget):
    """Full-window background painting a dark satin anthracite texture, cached as a pixmap."""

    def __init__(self, parent: Optional[QWidget] = None) -> None:
        super().__init__(parent)
        self._cache: Optional[QPixmap] = None
        self.setAttribute(Qt.WidgetAttribute.WA_StyledBackground, True)

    def resizeEvent(self, event) -> None:  # noqa: N802 (Qt override)
        pm = QPixmap(self.size())
        p = QPainter(pm)
        paint_anthracite_satin(p, QRectF(0, 0, self.width(), self.height()))
        p.end()
        self._cache = pm
        super().resizeEvent(event)

    def paintEvent(self, event) -> None:  # noqa: N802
        painter = QPainter(self)
        if self._cache is not None:
            painter.drawPixmap(0, 0, self._cache)
        else:
            paint_anthracite_satin(painter, QRectF(0, 0, self.width(), self.height()))
