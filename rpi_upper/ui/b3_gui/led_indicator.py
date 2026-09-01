"""
b3_gui/led_indicator.py

LED ronde à relief (bombée, reflet glossy) -- copie fidèle de
dashboard_ui/vintage/led_indicator.py (Pi lower), sans BeatLedRow
(non pertinent ici). Utilisée pour l'indicateur d'état des process audio
sur la page System -- voir decision utilisateur.
"""

from __future__ import annotations

from typing import Optional

from PySide6.QtCore import Qt, QPointF
from PySide6.QtGui import QPainter, QColor, QPen, QBrush, QRadialGradient
from PySide6.QtWidgets import QWidget, QSizePolicy

from .theme import sc, PAL


class LedIndicator(QWidget):
    """Une LED ronde à relief : anneau métallique sombre, dôme bombé avec
    reflet glossy (dégradé radial), lueur diffuse autour quand allumée."""

    _COLORS = {
        "red": (PAL.LED_RED_ON, PAL.LED_RED_OFF, PAL.LED_RED_GLOW),
        "green": (PAL.LED_GREEN_ON, PAL.LED_GREEN_OFF, PAL.LED_GREEN_GLOW),
    }

    def __init__(self, color: str = "green", diameter: int = 22,
                 parent: Optional[QWidget] = None) -> None:
        super().__init__(parent)
        self._on = False
        self._color = color
        self._diameter = diameter
        self.setFixedSize(sc(diameter), sc(diameter))
        self.setSizePolicy(QSizePolicy.Policy.Fixed, QSizePolicy.Policy.Fixed)

    def set_on(self, on: bool) -> None:
        if on != self._on:
            self._on = on
            self.update()

    def is_on(self) -> bool:
        return self._on

    def paintEvent(self, event) -> None:  # noqa: N802
        painter = QPainter(self)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)

        on_color, off_color, glow_color = self._COLORS.get(self._color, self._COLORS["green"])
        w, h = self.width(), self.height()
        cx, cy = w / 2, h / 2
        r = min(w, h) / 2

        if self._on:
            halo = QRadialGradient(QPointF(cx, cy), r * 1.8)
            halo.setColorAt(0.0, glow_color)
            halo.setColorAt(1.0, QColor(glow_color.red(), glow_color.green(), glow_color.blue(), 0))
            painter.setPen(Qt.PenStyle.NoPen)
            painter.setBrush(QBrush(halo))
            painter.drawEllipse(QPointF(cx, cy), r * 1.8, r * 1.8)

        painter.setPen(QPen(PAL.LED_BEZEL.darker(140), max(1.0, r * 0.12)))
        painter.setBrush(QBrush(PAL.LED_BEZEL))
        painter.drawEllipse(QPointF(cx, cy), r * 0.92, r * 0.92)

        body_color = on_color if self._on else off_color
        dome_r = r * 0.72
        grad = QRadialGradient(QPointF(cx - dome_r * 0.35, cy - dome_r * 0.4), dome_r * 1.4)
        grad.setColorAt(0.0, body_color.lighter(170) if self._on else body_color.lighter(130))
        grad.setColorAt(0.45, body_color)
        grad.setColorAt(1.0, body_color.darker(160))
        painter.setPen(QPen(body_color.darker(200), 0.8))
        painter.setBrush(QBrush(grad))
        painter.drawEllipse(QPointF(cx, cy), dome_r, dome_r)

        hl_r = dome_r * 0.28
        hl = QRadialGradient(QPointF(cx - dome_r * 0.35, cy - dome_r * 0.42), hl_r)
        hl.setColorAt(0.0, QColor(255, 255, 255, 190 if self._on else 90))
        hl.setColorAt(1.0, QColor(255, 255, 255, 0))
        painter.setPen(Qt.PenStyle.NoPen)
        painter.setBrush(QBrush(hl))
        painter.drawEllipse(QPointF(cx - dome_r * 0.35, cy - dome_r * 0.42), hl_r, hl_r)
