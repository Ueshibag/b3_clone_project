"""
b3_gui/drawbar_buttons.py

The 6 fixed drawbar-preset buttons, and the A/B live-bank selector buttons.
"""

from __future__ import annotations

from typing import Optional

from PySide6.QtCore import Qt, QRectF, QPointF
from PySide6.QtGui import QPainter, QColor, QPen, QBrush, QFontMetrics
from PySide6.QtWidgets import QPushButton, QSizePolicy, QWidget

from . import theme  # PRESET_BTN_WIDTH/HEIGHT are reassigned after import --
                      # always read them as theme.PRESET_BTN_WIDTH, never
                      # `from .theme import PRESET_BTN_WIDTH` (see theme.py).
from .theme import sc, vintage_font, PAL


class _DrawbarButtonBase(QPushButton):
    """
    Shared painting logic for a 9-drawbar thumbnail button: dark frame,
    amber active border/glow, 9 grooves with tick marks and a single
    uniform-coloured knob per drawbar.

    Drawbars are rendered top-anchored: position 0 (pushed in) shows only a
    small stub near the top of the slot, pulled all the way out (8) fills
    the whole groove -- matching how the physical knobs read.
    """

    _MIN_STUB_FRACTION = 0.07

    def __init__(self, parent: Optional[QWidget] = None) -> None:
        super().__init__(parent)
        self._active = False
        self.setMinimumSize(theme.PRESET_BTN_WIDTH, theme.PRESET_BTN_HEIGHT)
        self.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
        self.setCursor(Qt.CursorShape.PointingHandCursor)

    def set_active(self, active: bool) -> None:
        if active != self._active:
            self._active = active
            self.update()

    def _current_preset(self) -> str:
        raise NotImplementedError

    def paintEvent(self, event) -> None:  # noqa: N802
        painter = QPainter(self)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
        rect = QRectF(self.rect()).adjusted(1.5, 1.5, -1.5, -1.5)

        # Active preset = colours inverted (ivory rect, dark drawbars);
        # inactive = dark rect with an ivory perimeter and ivory drawbars.
        if self._active:
            bg_color = PAL.CREAM
            border_color = PAL.ANTHRACITE_DARK
            bar_color = PAL.DRAWBAR_ACTIVE
            slot_color = PAL.CREAM.darker(112)
        else:
            bg_color = PAL.PANEL_BG
            border_color = PAL.CREAM
            bar_color = PAL.DRAWBAR_UNIFORM
            slot_color = PAL.DRAWBAR_SLOT

        painter.setBrush(QBrush(bg_color))
        painter.setPen(QPen(border_color, 1.6))
        painter.drawRoundedRect(rect, 5, 5)

        preset = self._current_preset()
        n = 9
        pad_x, pad_top, pad_bot = 6, 8, 6
        slot_area = rect.adjusted(pad_x, pad_top, -pad_x, -pad_bot)
        slot_w = slot_area.width() / n
        groove_h = slot_area.height()
        min_stub = groove_h * self._MIN_STUB_FRACTION

        for i in range(n):
            ch = preset[i] if i < len(preset) and preset[i].isdigit() else "0"
            level = int(ch) / 8.0
            sx = slot_area.left() + i * slot_w
            groove = QRectF(sx + slot_w * 0.22, slot_area.top(),
                             slot_w * 0.56, groove_h)

            painter.setPen(Qt.PenStyle.NoPen)
            painter.setBrush(QBrush(slot_color))
            painter.drawRoundedRect(groove, 1.5, 1.5)

            tick_color = QColor(0, 0, 0, 70) if self._active else QColor(0, 0, 0, 90)
            painter.setPen(QPen(tick_color, 0.8))
            for t in range(1, 8):
                ty = groove.top() + groove.height() * t / 8
                painter.drawLine(QPointF(groove.left(), ty), QPointF(groove.right(), ty))

            bar_h = min_stub + (groove_h - min_stub) * level
            bar_rect = QRectF(groove.left(), groove.top(), groove.width(), bar_h)
            painter.setPen(Qt.PenStyle.NoPen)
            painter.setBrush(QBrush(bar_color))
            painter.drawRoundedRect(bar_rect, 1.5, 1.5)

            knob_w = groove.width() * 1.5
            knob_h = 5
            knob_rect = QRectF(groove.center().x() - knob_w / 2,
                                bar_rect.bottom() - knob_h, knob_w, knob_h)
            painter.setBrush(QBrush(bar_color.lighter(125) if not self._active else bar_color.darker(115)))
            painter.drawRoundedRect(knob_rect, 2, 2)


class DrawbarPresetButton(_DrawbarButtonBase):
    """Paints a fixed Hammond drawbar registration (9 bars) from a preset string."""

    def __init__(self, preset: str, parent: Optional[QWidget] = None) -> None:
        super().__init__(parent)
        self.preset = preset

    def _current_preset(self) -> str:
        return self.preset


class BankSelectButton(QPushButton):
    """
    A/B live-bank selector button:
    ``main_label`` (e.g. "A", "B") is drawn large and bold (faux-bold, since
    the dashboard's display font has no bold instance) at ~75% of the
    button's height. ``sub_label`` (e.g. "Perc."), if given, is drawn
    smaller and dimmer right next to it.
    """

    def __init__(self, main_label: str, sub_label: str = "",
                 parent: Optional[QWidget] = None) -> None:
        super().__init__(parent)
        self._active = False
        self.main_label = main_label
        self.sub_label = sub_label
        self.setCursor(Qt.CursorShape.PointingHandCursor)
        self.setMinimumSize(theme.PRESET_BTN_WIDTH, theme.PRESET_BTN_HEIGHT)
        self.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)

    def set_active(self, active: bool) -> None:
        if active != self._active:
            self._active = active
            self.update()

    @staticmethod
    def _draw_faux_bold(painter: QPainter, rect: QRectF, text: str, color: QColor) -> None:
        """Draws text 4x with a sub-pixel offset -- a cheap faux-bold trick
        for a font family that doesn't expose a real bold weight."""
        painter.setPen(QPen(color))
        for dx, dy in ((0.0, 0.0), (0.6, 0.0), (0.0, 0.6), (0.6, 0.6)):
            painter.drawText(rect.translated(dx, dy), Qt.AlignmentFlag.AlignCenter, text)

    def paintEvent(self, event) -> None:  # noqa: N802
        painter = QPainter(self)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
        rect = QRectF(self.rect()).adjusted(1.5, 1.5, -1.5, -1.5)

        if self._active:
            bg_color, border_color = PAL.CREAM, PAL.ANTHRACITE_DARK
            text_color = PAL.ANTHRACITE_DARK
            sub_color = QColor(PAL.ANTHRACITE_DARK).lighter(200)
        else:
            bg_color, border_color = PAL.PANEL_BG, PAL.CREAM
            text_color = PAL.CREAM
            sub_color = PAL.CREAM_DIM

        painter.setBrush(QBrush(bg_color))
        painter.setPen(QPen(border_color, 1.6))
        painter.drawRoundedRect(rect, 5, 5)

        main_font = vintage_font(1)
        main_font.setPixelSize(max(1, round(rect.height() * 0.75)))
        fm_main = QFontMetrics(main_font)
        main_w = fm_main.horizontalAdvance(self.main_label)

        if self.sub_label:
            sub_font = vintage_font(sc(11))
            fm_sub = QFontMetrics(sub_font)
            sub_w = fm_sub.horizontalAdvance(self.sub_label)
            gap = rect.width() * 0.05
            total_w = main_w + gap + sub_w
            start_x = rect.center().x() - total_w / 2

            main_rect = QRectF(start_x, rect.top(), main_w, rect.height())
            painter.setFont(main_font)
            self._draw_faux_bold(painter, main_rect, self.main_label, text_color)

            sub_rect = QRectF(start_x + main_w + gap, rect.top(), sub_w + 4, rect.height())
            painter.setFont(sub_font)
            painter.setPen(QPen(sub_color))
            painter.drawText(sub_rect, Qt.AlignmentFlag.AlignCenter, self.sub_label)
        else:
            painter.setFont(main_font)
            self._draw_faux_bold(painter, rect, self.main_label, text_color)
