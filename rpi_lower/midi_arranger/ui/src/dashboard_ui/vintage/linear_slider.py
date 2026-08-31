"""
dashboard_ui/vintage/linear_slider.py

Potentiomètre rectiligne (slider horizontal) : rainure sombre encastrée
dans le panneau, curseur ivoire biseauté déplaçable au doigt -- pour le
volume général de l'arrangeur.
"""

from __future__ import annotations

from typing import Optional

from PySide6.QtCore import Qt, QRectF, QPointF, Signal
from PySide6.QtGui import QPainter, QColor, QPen, QBrush, QLinearGradient
from PySide6.QtWidgets import QWidget, QSizePolicy

from .theme import sc, PAL


class LinearSlider(QWidget):
    """Slider horizontal 0-100, valeur entière. `changed(int)` émis pendant
    le glissement (utilisable directement pour un envoi OSC continu ou
    throttlé par l'appelant)."""

    changed = Signal(int)

    def __init__(self, value: int = 80, handle_width: int = 34, track_height: int = 46,
                 parent: Optional[QWidget] = None) -> None:
        super().__init__(parent)
        self._value = max(0, min(100, value))
        self._dragging = False
        # handle_width/track_height parametrables (defauts = valeurs
        # d'origine, inchangees pour tout appelant existant) -- voir le
        # slider MASTER du panneau VOLUME, agrandi pour l'ergonomie tactile
        # (decision utilisateur). Min ET max fixes a la meme valeur (pas
        # seulement setMinimumHeight) : la politique de taille verticale
        # "Fixed" ne suffisait pas a elle seule a empecher le widget de
        # s'etirer bien au-dela (480px constates en pratique) quand le
        # layout parent lui laissait de l'espace vertical disponible.
        self._handle_w = sc(handle_width)
        track_h = sc(track_height)
        self.setMinimumHeight(track_h)
        self.setMaximumHeight(track_h)
        self.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
        self.setCursor(Qt.CursorShape.PointingHandCursor)

    def value(self) -> int:
        return self._value

    def set_value(self, value: int, emit: bool = False) -> None:
        value = max(0, min(100, int(value)))
        if value != self._value:
            self._value = value
            self.update()
            if emit:
                self.changed.emit(self._value)

    # --- interaction tactile/souris -----------------------------------------

    def _value_from_x(self, x: float) -> int:
        track = self._track_rect()
        usable = track.width() - self._handle_w
        if usable <= 0:
            return self._value
        ratio = (x - track.left() - self._handle_w / 2) / usable
        return max(0, min(100, round(ratio * 100)))

    def mousePressEvent(self, event) -> None:  # noqa: N802
        self._dragging = True
        self.set_value(self._value_from_x(event.position().x()), emit=True)

    def mouseMoveEvent(self, event) -> None:  # noqa: N802
        if self._dragging:
            self.set_value(self._value_from_x(event.position().x()), emit=True)

    def mouseReleaseEvent(self, event) -> None:  # noqa: N802
        self._dragging = False

    # --- dessin ---------------------------------------------------------------

    def _track_rect(self) -> QRectF:
        h = sc(10)
        return QRectF(self._handle_w / 2, (self.height() - h) / 2,
                      self.width() - self._handle_w, h)

    def paintEvent(self, event) -> None:  # noqa: N802
        painter = QPainter(self)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)

        track = self._track_rect()
        painter.setPen(QPen(PAL.PANEL_EDGE, 1.2))
        painter.setBrush(QBrush(PAL.DRAWBAR_SLOT))
        painter.drawRoundedRect(track, track.height() / 2, track.height() / 2)

        ratio = self._value / 100.0
        fill_w = track.width() * ratio
        if fill_w > 1:
            fill_rect = QRectF(track.left(), track.top(), fill_w, track.height())
            painter.setPen(Qt.PenStyle.NoPen)
            painter.setBrush(QBrush(PAL.CREAM_DIM))
            painter.drawRoundedRect(fill_rect, track.height() / 2, track.height() / 2)

        handle_cx = track.left() + track.width() * ratio
        handle_rect = QRectF(handle_cx - self._handle_w / 2, 0,
                              self._handle_w, self.height()).adjusted(1.5, 1.5, -1.5, -1.5)

        shadow = handle_rect.translated(sc(1.5), sc(2))
        painter.setPen(Qt.PenStyle.NoPen)
        painter.setBrush(QBrush(QColor(0, 0, 0, 90)))
        painter.drawRoundedRect(shadow, 6, 6)

        grad = QLinearGradient(handle_rect.topLeft(), handle_rect.bottomLeft())
        grad.setColorAt(0.0, PAL.CREAM.lighter(112))
        grad.setColorAt(0.55, PAL.CREAM)
        grad.setColorAt(1.0, PAL.CREAM.darker(112))
        painter.setPen(QPen(PAL.ANTHRACITE_DARK, 1.3))
        painter.setBrush(QBrush(grad))
        painter.drawRoundedRect(handle_rect, 6, 6)

        painter.setPen(QPen(QColor(0, 0, 0, 90), 1.2))
        gx = handle_rect.center().x()
        for dx in (-5, 0, 5):
            painter.drawLine(QPointF(gx + dx, handle_rect.top() + 8),
                              QPointF(gx + dx, handle_rect.bottom() - 8))
