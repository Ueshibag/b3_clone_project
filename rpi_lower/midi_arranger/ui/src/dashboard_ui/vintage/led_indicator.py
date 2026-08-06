"""
dashboard_ui/vintage/led_indicator.py

LED ronde à relief (bombée, reflet glossy), construite sur le même principe
de dégradé radial que les knobs de knobs.py -- n'existait pas dans le GUI de
l'orgue (les LEDs de tempo sont propres au dashboard arrangeur), conçue à
partir de la référence image fournie (deux LEDs rouge/verte à l'aspect
"témoin d'activité réseau", ex. FileZilla).

TempoLedPair combine deux LedIndicator (rouge = temps fort, verte = temps
faible) pour le battement visuel du métronome/arrangeur.
"""

from __future__ import annotations

from typing import Optional

from PySide6.QtCore import Qt, QPointF
from PySide6.QtGui import QPainter, QColor, QPen, QBrush, QRadialGradient
from PySide6.QtWidgets import QWidget, QHBoxLayout, QSizePolicy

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

        # Lueur diffuse autour de la LED quand allumée.
        if self._on:
            halo = QRadialGradient(QPointF(cx, cy), r * 1.8)
            halo.setColorAt(0.0, glow_color)
            halo.setColorAt(1.0, QColor(glow_color.red(), glow_color.green(), glow_color.blue(), 0))
            painter.setPen(Qt.PenStyle.NoPen)
            painter.setBrush(QBrush(halo))
            painter.drawEllipse(QPointF(cx, cy), r * 1.8, r * 1.8)

        # Anneau métallique sombre (bezel).
        painter.setPen(QPen(PAL.LED_BEZEL.darker(140), max(1.0, r * 0.12)))
        painter.setBrush(QBrush(PAL.LED_BEZEL))
        painter.drawEllipse(QPointF(cx, cy), r * 0.92, r * 0.92)

        # Dôme bombé avec reflet -- centre du dégradé décalé en haut à
        # gauche pour l'effet de relief glossy.
        body_color = on_color if self._on else off_color
        dome_r = r * 0.72
        grad = QRadialGradient(QPointF(cx - dome_r * 0.35, cy - dome_r * 0.4), dome_r * 1.4)
        grad.setColorAt(0.0, body_color.lighter(170) if self._on else body_color.lighter(130))
        grad.setColorAt(0.45, body_color)
        grad.setColorAt(1.0, body_color.darker(160))
        painter.setPen(QPen(body_color.darker(200), 0.8))
        painter.setBrush(QBrush(grad))
        painter.drawEllipse(QPointF(cx, cy), dome_r, dome_r)

        # Point de reflet spécifique (highlight), comme une bulle de lumière.
        hl_r = dome_r * 0.28
        hl = QRadialGradient(QPointF(cx - dome_r * 0.35, cy - dome_r * 0.42), hl_r)
        hl.setColorAt(0.0, QColor(255, 255, 255, 190 if self._on else 90))
        hl.setColorAt(1.0, QColor(255, 255, 255, 0))
        painter.setPen(Qt.PenStyle.NoPen)
        painter.setBrush(QBrush(hl))
        painter.drawEllipse(QPointF(cx - dome_r * 0.35, cy - dome_r * 0.42), hl_r, hl_r)


class BeatLedRow(QWidget):
    """4 LEDs en ligne (1 rouge = temps 1, 3 vertes = temps 2/3/4) -- une
    seule allumée à la fois, celle du temps courant. En mesure à 3 temps, la
    4e LED reste simplement inutilisée."""

    def __init__(self, diameter: int = 22, parent: Optional[QWidget] = None) -> None:
        super().__init__(parent)
        layout = QHBoxLayout(self)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.setSpacing(sc(26))
        self.leds: list[LedIndicator] = [
            LedIndicator(color="red", diameter=diameter),
            LedIndicator(color="green", diameter=diameter),
            LedIndicator(color="green", diameter=diameter),
            LedIndicator(color="green", diameter=diameter),
        ]
        for led in self.leds:
            layout.addWidget(led)

    def set_beat(self, index: int) -> None:
        """Allume la LED du temps `index` (0-based), éteint les autres."""
        for i, led in enumerate(self.leds):
            led.set_on(i == index)

    def clear(self) -> None:
        for led in self.leds:
            led.set_on(False)
