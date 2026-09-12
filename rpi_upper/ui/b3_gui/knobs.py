"""
b3_gui/knobs.py

Matte-black rotary knobs: the continuous Volume/Reverb/Overdrive knob, and
the 6-position Vibrato/Chorus selector.
"""

from __future__ import annotations

import math
from typing import Optional

from PySide6.QtCore import Qt, QRectF, QPointF, Signal
from PySide6.QtGui import QPainter, QColor, QPen, QBrush, QRadialGradient
from PySide6.QtWidgets import QWidget, QSizePolicy

from .theme import sc, vintage_font, PAL


class RotaryKnob(QWidget):
    """
    Matte black cylindrical rotary knob: a static ivory arc on the panel
    marks the knob's total travel, a brighter ivory fill shows how far it's
    turned, and a small ivory index on the knob's own rim shows the exact
    position -- replacing the old 7-segment readouts for Volume, Reverb,
    Overdrive and Vibrato/Chorus.

    Provides ``set(progress: float 0..1)`` with the same signature as the
    old ``CTkProgressBar``/``SevenSegmentDisplay`` API, so it's a drop-in
    replacement for ``volume_progress`` / ``reverb_progress`` /
    ``overdrive_progress`` without touching the controller.

    For a discrete/stepped control (Vibrato/Chorus's 6 positions), pass
    ``steps=6`` and use ``set_step_index()`` / ``set_code()`` instead.

    Touch/mouse-interactive for CONTINUOUS knobs only (``steps=None`` --
    Volume/Reverb/Overdrive; the stepped Vibrato/Chorus selector stays
    display-only, driven by the physical Hammond switch, voir decision
    utilisateur) : glisser verticalement sur le widget fait tourner le
    bouton (haut = augmente, bas = diminue -- plus fiable au doigt qu'un
    vrai geste de rotation sur un petit ecran tactile) et emet
    ``valueChanged(float)`` a chaque changement issu d'une interaction
    utilisateur -- jamais emis par un appel programmatique a ``set()``,
    qui reste reserve a la mise a jour visuelle depuis le controleur (evite
    toute boucle de retroaction). Remplace les 3 encodeurs rotatifs
    physiques Volume/Reverb/Overdrive (voir decisions.md) -- l'ecart de
    course complet (haut de l'ecran a bas de l'ecran) correspond a un
    parcours 0.0->1.0, une glisse partielle donne un deplacement
    proportionnel a partir de la position ACTUELLE (pas de saut a la
    position du doigt), pour un geste de reglage fin naturel au pouce.
    """

    ANGLE_START = 225.0  # degrees, math convention (0=east, 90=north); "7 o'clock"
    ANGLE_END = -45.0    # "5 o'clock"
    SPAN = ANGLE_END - ANGLE_START  # -270 degrees, swept clockwise through the top

    # Course verticale (en pixels a l'echelle de reference, avant sc())
    # correspondant a un parcours complet 0.0->1.0 -- suffisamment long
    # pour un reglage fin, sans exiger un geste irrealiste sur un ecran de
    # 7 pouces.
    _DRAG_FULL_SPAN = 220

    valueChanged = Signal(float)

    def __init__(self, steps: Optional[int] = None, parent: Optional[QWidget] = None) -> None:
        super().__init__(parent)
        self._steps = steps
        self._progress = 0.0
        self._value_text = ""
        self.setFixedSize(sc(100), sc(128))
        self.setSizePolicy(QSizePolicy.Policy.Fixed, QSizePolicy.Policy.Fixed)
        self._drag_active = False
        self._drag_start_y = 0.0
        self._drag_start_progress = 0.0
        if self._steps is None:
            self.setCursor(Qt.CursorShape.PointingHandCursor)

    def set(self, progress: float) -> None:
        """progress in [0.0, 1.0]. For continuous (non-stepped) knobs, the
        small readout text is derived automatically (same 0-99 formatting
        the old 7-segment displays used)."""
        self._progress = max(0.0, min(1.0, float(progress)))
        if self._steps is None:
            self._value_text = f"{round(self._progress * 99):02d}"
        self.update()

    def set_step_index(self, index: int) -> None:
        """For stepped knobs: rotates to the given 0-based step out of `steps`."""
        if self._steps and self._steps > 1:
            self._progress = max(0, min(self._steps - 1, index)) / (self._steps - 1)
            self.update()

    def set_code(self, text: str) -> None:
        """Sets the small text readout under the knob (e.g. 'C2')."""
        if text != self._value_text:
            self._value_text = text
            self.update()

    def mousePressEvent(self, event) -> None:  # noqa: N802
        if self._steps is not None:
            return  # bouton stepped (Vibrato/Chorus) : reste display-only
        self._drag_active = True
        self._drag_start_y = event.position().y()
        self._drag_start_progress = self._progress
        event.accept()

    def mouseMoveEvent(self, event) -> None:  # noqa: N802
        if not self._drag_active:
            return
        # Glisser vers le HAUT (delta_y negatif) augmente la valeur --
        # convention naturelle (comme un fader vertical), voir docstring
        # de la classe pour le raisonnement complet.
        delta_y = event.position().y() - self._drag_start_y
        delta_progress = -delta_y / sc(self._DRAG_FULL_SPAN)
        new_progress = max(0.0, min(1.0, self._drag_start_progress + delta_progress))
        if new_progress != self._progress:
            self._progress = new_progress
            if self._steps is None:
                self._value_text = f"{round(self._progress * 99):02d}"
            self.update()
            self.valueChanged.emit(self._progress)
        event.accept()

    def mouseReleaseEvent(self, event) -> None:  # noqa: N802
        self._drag_active = False
        event.accept()

    def _pt(self, cx: float, cy: float, angle_deg: float, r: float) -> QPointF:
        ang = math.radians(angle_deg)
        return QPointF(cx + math.cos(ang) * r, cy - math.sin(ang) * r)

    def paintEvent(self, event) -> None:  # noqa: N802
        painter = QPainter(self)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)

        w = self.width()
        text_h = sc(26)
        dial_h = self.height() - text_h
        knob_r = min(w, dial_h) * 0.30
        cx = w / 2
        cy = dial_h / 2 + 2
        arc_r = knob_r * 1.55

        # background travel arc (dim ivory) -- the knob's total course
        track_pen = QPen(QColor(PAL.CREAM.red(), PAL.CREAM.green(), PAL.CREAM.blue(), 55), 4)
        track_pen.setCapStyle(Qt.PenCapStyle.RoundCap)
        painter.setPen(track_pen)
        painter.drawArc(QRectF(cx - arc_r, cy - arc_r, arc_r * 2, arc_r * 2),
                         int(self.ANGLE_START * 16), int(self.SPAN * 16))

        # filled ivory arc showing the current position
        fill_pen = QPen(PAL.CREAM, 4)
        fill_pen.setCapStyle(Qt.PenCapStyle.RoundCap)
        painter.setPen(fill_pen)
        painter.drawArc(QRectF(cx - arc_r, cy - arc_r, arc_r * 2, arc_r * 2),
                         int(self.ANGLE_START * 16), int(self.SPAN * self._progress * 16))

        # matte black cylindrical knob body
        grad = QRadialGradient(QPointF(cx - knob_r * 0.3, cy - knob_r * 0.3), knob_r * 1.6)
        grad.setColorAt(0.0, QColor("#3c3c3e"))
        grad.setColorAt(0.55, QColor("#201f21"))
        grad.setColorAt(1.0, QColor("#0b0b0c"))
        painter.setPen(QPen(QColor("#040404"), 1.4))
        painter.setBrush(QBrush(grad))
        painter.drawEllipse(QPointF(cx, cy), knob_r, knob_r)

        # subtle knurled grip texture around the rim
        painter.setPen(QPen(QColor(0, 0, 0, 110), 1.0))
        for i in range(28):
            a = 360.0 * i / 28
            p1 = self._pt(cx, cy, a, knob_r * 0.90)
            p2 = self._pt(cx, cy, a, knob_r * 0.98)
            painter.drawLine(p1, p2)

        # ivory position index on the knob's rim
        angle = self.ANGLE_START + self.SPAN * self._progress
        p_out = self._pt(cx, cy, angle, knob_r * 0.92)
        p_in = self._pt(cx, cy, angle, knob_r * 0.45)
        index_pen = QPen(PAL.CREAM, 3)
        index_pen.setCapStyle(Qt.PenCapStyle.RoundCap)
        painter.setPen(index_pen)
        painter.drawLine(p_in, p_out)

        # small text readout below the knob
        if self._value_text:
            painter.setPen(QPen(PAL.CREAM))
            painter.setFont(vintage_font(sc(15)))
            painter.drawText(QRectF(0, dial_h - 2, w, text_h + 4), Qt.AlignmentFlag.AlignCenter, self._value_text)


class VibratoChorusSelector(QWidget):
    """
    6-position rotary selector modelled on the physical Hammond Vibrato/
    Chorus switch: a matte black knurled knob with a short ivory index on
    its rim pointing at the current position, "VIBRATO & CHORUS" engraved
    on the knob face itself (3 lines, rotating with the knob so the text
    always stays perpendicular to the index -- like a label printed on the
    rotating cap itself, not on the static panel), and the 6 position labels
    arranged like clock numerals around the dial (V-3 at 12, C-3 at 2, V-1 at 4,
    C-1 at 6, V-2 at 8, C-2 at 10).
    """

    # Bearing degrees (0 = straight up/12 o'clock, clockwise) for each
    # physical position, laid out like clock numerals.
    _POSITIONS = {
        "V-3": 0, "C-3": 60, "V-1": 120, "C-1": 180, "V-2": 240, "C-2": 300,
    }
    # How each label's text box is anchored relative to its point on the
    # dial: 'top'/'bottom' centre the text above/below the point, 'left'/
    # 'right' extend it sideways.
    _ANCHOR = {
        "V-3": "top", "C-3": "right", "V-1": "right",
        "C-1": "bottom", "V-2": "left", "C-2": "left",
    }

    def __init__(self, side: Optional[int] = None, parent: Optional[QWidget] = None) -> None:
        super().__init__(parent)
        self._selection = "C-2"
        s = side if side is not None else sc(240)
        self.setFixedSize(s, s)
        self.setSizePolicy(QSizePolicy.Policy.Fixed, QSizePolicy.Policy.Fixed)

    def set_selection(self, label: str) -> None:
        if label in self._POSITIONS and label != self._selection:
            self._selection = label
            self.update()

    @staticmethod
    def _bearing_to_math(bearing_deg: float) -> float:
        """0deg=up, clockwise -> standard math angle (0deg=east, CCW+)."""
        return 90.0 - bearing_deg

    def _pt(self, cx: float, cy: float, bearing_deg: float, r: float) -> QPointF:
        ang = math.radians(self._bearing_to_math(bearing_deg))
        return QPointF(cx + math.cos(ang) * r, cy - math.sin(ang) * r)

    def paintEvent(self, event) -> None:  # noqa: N802
        painter = QPainter(self)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
        w, h = self.width(), self.height()
        cx, cy = w / 2, h / 2
        outer_r = min(w, h) * 0.32
        bearing = self._POSITIONS[self._selection]

        # matte black knob body
        grad = QRadialGradient(QPointF(cx - outer_r * 0.3, cy - outer_r * 0.3), outer_r * 1.6)
        grad.setColorAt(0.0, QColor("#3c3c3e"))
        grad.setColorAt(0.55, QColor("#201f21"))
        grad.setColorAt(1.0, QColor("#0b0b0c"))
        painter.setPen(QPen(QColor("#040404"), 1.2))
        painter.setBrush(QBrush(grad))
        painter.drawEllipse(QPointF(cx, cy), outer_r, outer_r)

        # knurled grip notches around the knob's own rim -- longer and more
        # opaque than before so they read as an actual grooved grip rather
        # than faint dashes.
        painter.setPen(QPen(QColor(0, 0, 0, 170), 1.8))
        for i in range(32):
            a = 360.0 * i / 32
            p1 = self._pt(cx, cy, a, outer_r * 0.76)
            p2 = self._pt(cx, cy, a, outer_r * 0.985)
            painter.drawLine(p1, p2)
        # a thin highlight next to each groove for a bit of dimensionality
        painter.setPen(QPen(QColor(255, 255, 255, 40), 1.0))
        for i in range(32):
            a = 360.0 * i / 32 + 4.0
            p1 = self._pt(cx, cy, a, outer_r * 0.78)
            p2 = self._pt(cx, cy, a, outer_r * 0.97)
            painter.drawLine(p1, p2)

        # "VIBRATO & CHORUS" engraved on the knob face, 3 lines -- printed on
        # the rotating cap itself, so it turns together with the index and
        # always reads perpendicular to it (this is drawn in a coordinate
        # frame rotated by the current bearing).
        painter.save()
        painter.translate(cx, cy)
        painter.rotate(bearing)
        painter.setFont(vintage_font(sc(11), tracking=90))
        painter.setPen(QPen(PAL.CREAM_DIM))
        legend_w = outer_r * 1.3
        line_h = sc(14)
        local_start_y = -line_h * 1.4
        for i, line in enumerate(["VIBRATO", "&", "CHORUS"]):
            painter.drawText(QRectF(-legend_w / 2, local_start_y + i * line_h, legend_w, line_h),
                              Qt.AlignmentFlag.AlignCenter, line)
        painter.restore()

        # short ivory index on the knob's rim, pointing at the selection
        # (same style as the Volume/Reverb/Overdrive knobs)
        p_out = self._pt(cx, cy, bearing, outer_r * 0.92)
        p_in = self._pt(cx, cy, bearing, outer_r * 0.55)
        pen = QPen(PAL.CREAM, 3)
        pen.setCapStyle(Qt.PenCapStyle.RoundCap)
        painter.setPen(pen)
        painter.drawLine(p_in, p_out)

        # position labels, laid out like clock numerals around the dial
        gap = sc(10)
        label_dist = outer_r + gap
        text_w, text_h = sc(34), sc(16)
        painter.setFont(vintage_font(sc(12)))
        painter.setPen(QPen(PAL.CREAM))
        for label, pos_bearing in self._POSITIONS.items():
            p = self._pt(cx, cy, pos_bearing, label_dist)
            anchor = self._ANCHOR[label]
            if anchor == "right":
                rect = QRectF(p.x(), p.y() - text_h / 2, text_w, text_h)
                align = Qt.AlignmentFlag.AlignLeft | Qt.AlignmentFlag.AlignVCenter
            elif anchor == "left":
                rect = QRectF(p.x() - text_w, p.y() - text_h / 2, text_w, text_h)
                align = Qt.AlignmentFlag.AlignRight | Qt.AlignmentFlag.AlignVCenter
            elif anchor == "top":
                rect = QRectF(p.x() - text_w / 2, p.y() - text_h, text_w, text_h)
                align = Qt.AlignmentFlag.AlignCenter
            else:  # bottom
                rect = QRectF(p.x() - text_w / 2, p.y(), text_w, text_h)
                align = Qt.AlignmentFlag.AlignCenter
            painter.drawText(rect, align, label)
