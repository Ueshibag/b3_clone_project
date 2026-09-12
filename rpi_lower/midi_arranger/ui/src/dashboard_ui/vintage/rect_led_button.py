"""
dashboard_ui/vintage/rect_led_button.py

Bouton avec une petite LED RECTANGULAIRE integree dans sa partie haute --
distinct de _labeled_button_with_led (main_window.py), qui empile une LED
RONDE separee au-dessus d'un bouton independant. Ici, la LED fait partie
integrante du meme widget peint (un seul mousePressEvent/paintEvent), pour
les boutons MAIN A-D / START / STOP du panneau ARRANGER (page 1) -- voir
gui_spec.txt : "petite LED rectangulaire integree au bouton dans sa partie
haute [...] s'allume quand le bouton est enfonce".

RectLedButton.set_active(True) allume la LED ET affiche le corps du bouton
en permanence "enfonce" (etat radio/toggle selectionne) -- meme semantique
que LabelButton.set_active, reutilisable avec ButtonGroup sans changement.
"""

from __future__ import annotations

from typing import Optional

from PySide6.QtCore import Qt, QRectF, QSize, QTimer
from PySide6.QtGui import QPainter, QColor, QPen, QBrush, QFontMetrics, QRadialGradient
from PySide6.QtWidgets import QPushButton, QSizePolicy, QWidget

from .theme import sc, vintage_font, PAL
from .control_buttons import _paint_ivory_bevel, _TEXT_COLOR

_LED_COLORS = {
    "red": (PAL.LED_RED_ON, PAL.LED_RED_OFF, PAL.LED_RED_GLOW),
    "green": (PAL.LED_GREEN_ON, PAL.LED_GREEN_OFF, PAL.LED_GREEN_GLOW),
}

# Periode du clignotement (ms) -- utilisee pour visualiser une section en
# cours de transition (Fill/Intro/Ending, voir decisions.md) : assez rapide
# pour lire clairement "en cours", assez lent pour rester confortable a
# l'oeil sur un ecran regarde en continu.
_BLINK_INTERVAL_MS = 400


class RectLedButton(QPushButton):
    """LabelButton + LED rectangulaire integree dans la partie haute du
    bouton (pas un widget separe empile au-dessus, voir docstring du
    module). `set_active(True)` allume la LED en continu (etat
    radio/toggle) -- utilisable directement avec ButtonGroup, qui appelle
    set_active(i == index) sur chaque bouton du groupe sans se soucier de
    son type exact.

    `set_blinking(True)` fait clignoter la LED independamment de l'etat
    actif/enfonce du bouton -- utilise pour visualiser une section en
    cours de transition (Fill vers ce Main, ou Intro/Ending en train de
    jouer) : le bouton n'est pas encore "actif" (la transition n'est pas
    terminee) mais sa LED doit deja signaler que quelque chose se joue en
    ce moment vers/pour lui. Mutuellement exclusif avec l'etat actif fixe
    -- desactiver le clignotement (set_blinking(False)) revient a l'etat
    pilote par set_active()."""

    def __init__(self, label: str, led_color: str = "red",
                 size: tuple[int, int] = (150, 64), font_size: int = 15,
                 parent: Optional[QWidget] = None) -> None:
        super().__init__(parent)
        self._active = False
        self._pressed_visual = False
        self._blinking = False
        self._blink_on = False
        self.label = label
        self._font_size = font_size
        self._led_color = led_color
        self.setCursor(Qt.CursorShape.PointingHandCursor)
        self.setMinimumSize(sc(size[0]), sc(size[1]))
        self.setSizePolicy(QSizePolicy.Policy.Preferred, QSizePolicy.Policy.Fixed)

        self._blink_timer = QTimer(self)
        self._blink_timer.setInterval(_BLINK_INTERVAL_MS)
        self._blink_timer.timeout.connect(self._on_blink_tick)

    def set_active(self, active: bool) -> None:
        if active != self._active:
            self._active = active
            self.update()

    def is_active(self) -> bool:
        return self._active

    def set_blinking(self, blinking: bool) -> None:
        if blinking == self._blinking:
            return
        self._blinking = blinking
        if blinking:
            self._blink_on = True
            self._blink_timer.start()
        else:
            self._blink_timer.stop()
        self.update()

    def is_blinking(self) -> bool:
        return self._blinking

    def _on_blink_tick(self) -> None:
        self._blink_on = not self._blink_on
        self.update()

    def sizeHint(self) -> QSize:  # noqa: N802
        return self.minimumSize()

    def mousePressEvent(self, event) -> None:  # noqa: N802
        self._pressed_visual = True
        self.update()
        super().mousePressEvent(event)

    def mouseReleaseEvent(self, event) -> None:  # noqa: N802
        self._pressed_visual = False
        self.update()
        super().mouseReleaseEvent(event)

    @staticmethod
    def _draw_faux_bold(painter: QPainter, rect: QRectF, text: str, color: QColor) -> None:
        painter.setPen(QPen(color))
        for dx, dy in ((0.0, 0.0), (0.5, 0.0), (0.0, 0.5), (0.5, 0.5)):
            painter.drawText(rect.translated(dx, dy), Qt.AlignmentFlag.AlignCenter, text)

    def _paint_led(self, painter: QPainter, rect: QRectF, on: bool) -> None:
        """LED rectangulaire (coins legerement arrondis), meme esprit visuel
        que LedIndicator (lueur diffuse + degrade) mais en forme de barrette
        plutot que ronde -- voir gui_spec.txt."""
        on_color, off_color, glow_color = _LED_COLORS.get(self._led_color, _LED_COLORS["red"])
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)

        if on:
            cx, cy = rect.center().x(), rect.center().y()
            halo_r = max(rect.width(), rect.height()) * 0.9
            halo = QRadialGradient(cx, cy, halo_r)
            halo.setColorAt(0.0, glow_color)
            halo.setColorAt(1.0, QColor(glow_color.red(), glow_color.green(), glow_color.blue(), 0))
            painter.setPen(Qt.PenStyle.NoPen)
            painter.setBrush(QBrush(halo))
            painter.drawRoundedRect(rect.adjusted(-halo_r * 0.4, -halo_r * 0.4,
                                                   halo_r * 0.4, halo_r * 0.4), 3, 3)

        body_color = on_color if on else off_color
        painter.setPen(QPen(body_color.darker(180), 1.0))
        painter.setBrush(QBrush(body_color))
        painter.drawRoundedRect(rect, 2.5, 2.5)

    def paintEvent(self, event) -> None:  # noqa: N802
        painter = QPainter(self)
        rect = QRectF(self.rect()).adjusted(2.5, 2.5, -4, -4.5)
        pressed = self._active or self._pressed_visual
        content_rect = _paint_ivory_bevel(painter, rect, pressed)

        # LED : bande rectangulaire fine en haut du contenu -- largeur
        # divisee par 3 par rapport a la version initiale (0.76 -> 0.76/3
        # de la largeur du bouton), toujours centree horizontalement (voir
        # decision utilisateur).
        led_h = max(4.0, content_rect.height() * 0.14)
        led_margin = content_rect.width() * 0.3733
        led_rect = QRectF(
            content_rect.left() + led_margin, content_rect.top() + content_rect.height() * 0.08,
            content_rect.width() - 2 * led_margin, led_h,
        )
        # LED allumee si actif (fixe) OU si en train de clignoter sur sa
        # phase "allumee" (_blink_on, bascule par le minuteur -- voir
        # set_blinking()). Bug trouve en relisant ce fichier : la peinture
        # ne regardait que self._active, ignorant totalement _blink_on --
        # le minuteur tournait et rafraichissait bien le widget, mais rien
        # ne changeait jamais visuellement a l'ecran.
        led_on = self._blink_on if self._blinking else self._active
        self._paint_led(painter, led_rect, led_on)

        # Texte : sous la LED, centre dans le reste de l'espace.
        text_rect = QRectF(
            content_rect.left(), led_rect.bottom() + content_rect.height() * 0.04,
            content_rect.width(), content_rect.bottom() - led_rect.bottom() - content_rect.height() * 0.04,
        )
        text = self.label
        max_w = text_rect.width() * 0.92
        height_cap = max(9, round(text_rect.height() * 0.7))
        size_px = min(sc(self._font_size), height_cap)
        font = vintage_font(size_px)
        fm = QFontMetrics(font)
        while fm.horizontalAdvance(text) > max_w and size_px > 8:
            size_px -= 1
            font = vintage_font(size_px)
            fm = QFontMetrics(font)

        painter.setFont(font)
        self._draw_faux_bold(painter, text_rect, text, _TEXT_COLOR)
