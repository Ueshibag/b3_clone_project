"""
dashboard_ui/vintage/control_buttons.py

Boutons de contrôle génériques : toujours ivoire, texte/glyphe noir, avec un
ombrage 3D qui distingue l'état relâché (bombé, ombre portée) de l'état
enfoncé (aplati, légèrement assombri, contenu décalé) -- remplace l'ancien
principe de bascule de couleur ivoire/anthracite.

- GlyphButton : chevron gauche/droite (navigation) ou +/- (tempo/volume).
- LabelButton : bouton texte, avec état actif/inactif (utilisé seul pour
  START/STOP/FILL, ou en groupe pour des boutons radio -- voir
  ButtonGroup ci-dessous).
"""

from __future__ import annotations

from typing import Optional

from PySide6.QtCore import Qt, QRectF, QSize
from PySide6.QtGui import QPainter, QColor, QPen, QBrush, QLinearGradient, QFontMetrics
from PySide6.QtWidgets import QPushButton, QSizePolicy, QWidget

from .theme import sc, vintage_font, PAL

_TEXT_COLOR = QColor("#141414")
_BORDER_COLOR = PAL.ANTHRACITE_DARK


def _paint_ivory_bevel(painter: QPainter, rect: QRectF, pressed: bool,
                        corner_radius: float = 7.0) -> QRectF:
    """Peint le corps ivoire biseauté (ombre portée si relâché, aplati si
    enfoncé) et renvoie le rect à utiliser pour dessiner le contenu
    (texte/glyphe), légèrement décalé quand enfoncé pour accentuer l'effet."""
    painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)

    if not pressed:
        shadow = rect.translated(sc(2.5), sc(3))
        painter.setPen(Qt.PenStyle.NoPen)
        painter.setBrush(QBrush(QColor(0, 0, 0, 95)))
        painter.drawRoundedRect(shadow, corner_radius, corner_radius)

    grad = QLinearGradient(rect.topLeft(), rect.bottomLeft())
    if pressed:
        # Ombrage enfonce accentue : plus sombre, contraste plus marque
        # entre le haut (ombre interne) et le bas.
        grad.setColorAt(0.0, PAL.CREAM.darker(165))
        grad.setColorAt(0.12, PAL.CREAM.darker(140))
        grad.setColorAt(1.0, PAL.CREAM.darker(112))
        content_rect = rect.translated(sc(1.6), sc(2.2))
    else:
        grad.setColorAt(0.0, PAL.CREAM.lighter(112))
        grad.setColorAt(0.55, PAL.CREAM)
        grad.setColorAt(1.0, PAL.CREAM.darker(112))
        content_rect = rect

    painter.setPen(QPen(_BORDER_COLOR, 1.3))
    painter.setBrush(QBrush(grad))
    painter.drawRoundedRect(rect, corner_radius, corner_radius)

    if pressed:
        # Filet sombre en haut, pour accentuer le creux enfonce.
        inner_shadow = QPen(QColor(0, 0, 0, 110), 1.6)
        painter.setPen(inner_shadow)
        painter.drawLine(rect.left() + corner_radius, rect.top() + 2,
                          rect.right() - corner_radius, rect.top() + 2)
    else:
        highlight = QPen(QColor(255, 255, 255, 130), 1.2)
        painter.setPen(highlight)
        painter.drawLine(rect.left() + corner_radius, rect.top() + 1.5,
                          rect.right() - corner_radius, rect.top() + 1.5)

    return content_rect


class GlyphButton(QPushButton):
    """Bouton avec un glyphe dessiné (pas de texte) : chevron_left,
    chevron_right, plus, minus -- toujours ivoire/noir, avec ombrage
    enfoncé/relâché piloté par les événements souris."""

    def __init__(self, glyph: str, size: tuple[int, int] = (44, 56),
                 parent: Optional[QWidget] = None) -> None:
        super().__init__(parent)
        self._glyph = glyph
        self._pressed_visual = False
        self.setCursor(Qt.CursorShape.PointingHandCursor)
        self.setFixedSize(sc(size[0]), sc(size[1]))
        self.setSizePolicy(QSizePolicy.Policy.Fixed, QSizePolicy.Policy.Fixed)

    def mousePressEvent(self, event) -> None:  # noqa: N802
        self._pressed_visual = True
        self.update()
        super().mousePressEvent(event)

    def mouseReleaseEvent(self, event) -> None:  # noqa: N802
        self._pressed_visual = False
        self.update()
        super().mouseReleaseEvent(event)

    def paintEvent(self, event) -> None:  # noqa: N802
        painter = QPainter(self)
        rect = QRectF(self.rect()).adjusted(2.5, 2.5, -4, -4.5)
        content_rect = _paint_ivory_bevel(painter, rect, self._pressed_visual)

        cx, cy = content_rect.center().x(), content_rect.center().y()
        s = min(content_rect.width(), content_rect.height()) * 0.26
        pen = QPen(_TEXT_COLOR, max(2.2, sc(2.6)))
        pen.setCapStyle(Qt.PenCapStyle.RoundCap)
        pen.setJoinStyle(Qt.PenJoinStyle.RoundJoin)
        painter.setPen(pen)

        if self._glyph == "chevron_left":
            painter.drawLine(int(cx + s * 0.5), int(cy - s), int(cx - s * 0.5), int(cy))
            painter.drawLine(int(cx - s * 0.5), int(cy), int(cx + s * 0.5), int(cy + s))
        elif self._glyph == "chevron_right":
            painter.drawLine(int(cx - s * 0.5), int(cy - s), int(cx + s * 0.5), int(cy))
            painter.drawLine(int(cx + s * 0.5), int(cy), int(cx - s * 0.5), int(cy + s))
        elif self._glyph == "plus":
            painter.drawLine(int(cx - s), int(cy), int(cx + s), int(cy))
            painter.drawLine(int(cx), int(cy - s), int(cx), int(cy + s))
        elif self._glyph == "minus":
            painter.drawLine(int(cx - s), int(cy), int(cx + s), int(cy))


class LabelButton(QPushButton):
    """Bouton texte, toujours ivoire/noir. `set_active(True)` l'affiche en
    permanence "enfoncé" (état radio/toggle sélectionné) ; sinon l'ombrage
    enfoncé ne dure que le temps du clic (retour visuel tactile)."""

    def __init__(self, label: str, size: tuple[int, int] = (110, 56),
                 font_size: int = 15, vertical_expanding: bool = False,
                 parent: Optional[QWidget] = None) -> None:
        super().__init__(parent)
        self._active = False
        self._pressed_visual = False
        self.label = label
        self._font_size = font_size
        self.setCursor(Qt.CursorShape.PointingHandCursor)
        self.setMinimumSize(sc(size[0]), sc(size[1]))
        v_policy = QSizePolicy.Policy.Expanding if vertical_expanding else QSizePolicy.Policy.Fixed
        self.setSizePolicy(QSizePolicy.Policy.Preferred, v_policy)

    def set_active(self, active: bool) -> None:
        if active != self._active:
            self._active = active
            self.update()

    def is_active(self) -> bool:
        return self._active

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

    def paintEvent(self, event) -> None:  # noqa: N802
        painter = QPainter(self)
        rect = QRectF(self.rect()).adjusted(2.5, 2.5, -4, -4.5)
        pressed = self._active or self._pressed_visual
        content_rect = _paint_ivory_bevel(painter, rect, pressed)

        text = self.label
        max_w = content_rect.width() * 0.88
        height_cap = max(9, round(content_rect.height() * 0.42))
        size_px = min(sc(self._font_size), height_cap)
        font = vintage_font(size_px)
        fm = QFontMetrics(font)
        while fm.horizontalAdvance(text) > max_w and size_px > 8:
            size_px -= 1
            font = vintage_font(size_px)
            fm = QFontMetrics(font)

        painter.setFont(font)
        self._draw_faux_bold(painter, content_rect, text, _TEXT_COLOR)


class ButtonGroup:
    """Regroupe plusieurs LabelButton en comportement radio (un seul actif à
    la fois) -- pas un widget, juste un petit coordinateur, pour rester
    libre sur la disposition (colonne, ligne...) des boutons eux-mêmes.

    ``always_notify=True`` (utilise par main_group -- voir main_window.py) :
    appelle TOUJOURS le callback, meme en re-cliquant le bouton deja actif
    -- necessaire pour "Fill sur place" (reappuyer sur le MAIN courant
    declenche un Fill, ce n'est jamais un no-op) ET pour eviter un bug reel
    trouve sur materiel : le clignotement des LED pendant un Fill/Intro/
    Ending (voir _on_engine_transport_state) et le reset au changement de
    style (voir _reset_intro_ending_main_selection) appellent set_active()
    DIRECTEMENT sur les boutons, en contournant ce coordinateur -- self.
    _current se desynchronise alors silencieusement de l'etat REEL, et le
    filtre "deja actif" ci-dessous finissait par bloquer purement et
    simplement certains clics (le callback n'etait jamais appele, aucune
    commande OSC jamais envoyee). Par defaut (always_notify=False),
    comportement radio classique inchange pour les autres groupes (mode
    Metronome/Arranger, Start/Stop)."""

    def __init__(self, buttons: list[LabelButton], default_index: int = 0,
                 always_notify: bool = False) -> None:
        self._buttons = buttons
        self._on_change = None
        self._always_notify = always_notify
        for i, btn in enumerate(buttons):
            btn.set_active(i == default_index)
            btn.clicked.connect(lambda _checked=False, idx=i: self._select(idx))
        self._current = default_index

    def set_on_change(self, callback) -> None:
        self._on_change = callback

    def _select(self, index: int) -> None:
        if index == self._current and not self._always_notify:
            return
        self._current = index
        for i, btn in enumerate(self._buttons):
            btn.set_active(i == index)
        if self._on_change:
            self._on_change(index)

    def current_index(self) -> int:
        return self._current
