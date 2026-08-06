"""
b3_gui/theme.py

Vintage display font loading, the anthracite/ivory/brass colour palette,
and the UI_SCALE system that rescales every fixed-pixel size in this
package to whatever the real screen resolution turns out to be.
"""

from __future__ import annotations

import logging
from typing import Optional

from PySide6.QtGui import QColor, QFont, QFontDatabase
from PySide6.QtWidgets import QApplication

import b3_up_controller as ctl  # noqa: E402

from .paths import BASE_DIR

logger = logging.getLogger("b3clone")

# ---------------------------------------------------------------------------
# Vintage display font (Jost -- a geometric sans-serif in the Kabel/Futura
# tradition; keeps the sober "engraved instrument panel" feel without
# serifs, per request). Bundled as a .ttf next to this script and loaded via
# QFontDatabase so the look is identical on the Raspberry Pi regardless of
# which fonts happen to be installed there. Falls back to a generic
# sans-serif if the file is missing.
# ---------------------------------------------------------------------------
_FONT_PATH = BASE_DIR / "fonts" / "Jost-Regular.ttf"
_vintage_font_family: Optional[str] = None


def _ensure_vintage_font_loaded() -> str:
    global _vintage_font_family
    if _vintage_font_family is not None:
        return _vintage_font_family
    if _FONT_PATH.exists():
        font_id = QFontDatabase.addApplicationFont(str(_FONT_PATH))
        families = QFontDatabase.applicationFontFamilies(font_id)
        if families:
            _vintage_font_family = families[0]
            logger.info("Loaded vintage display font: %s", _vintage_font_family)
            return _vintage_font_family
    logger.warning(
        "Vintage display font not found at %s -- falling back to a generic "
        "sans-serif. Ship the fonts/ folder alongside this script to get the "
        "intended look.", _FONT_PATH,
    )
    _vintage_font_family = "DejaVu Sans"
    return _vintage_font_family


def vintage_font(size: int, bold: bool = False, tracking: int = 0) -> QFont:
    """The dashboard's display font (titles, section labels, knob captions).
    ``tracking`` adds letter-spacing (in percent, e.g. 130 = +30%) for the
    engraved-plate look of the section titles."""
    family = _ensure_vintage_font_loaded()
    font = QFont(family, size)
    if bold:
        font.setWeight(QFont.Weight.Bold)
    if tracking:
        font.setLetterSpacing(QFont.SpacingType.PercentageSpacing, tracking)
    return font


# ---------------------------------------------------------------------------
# Layout constants (mirrors b3_up_gui.py)
# ---------------------------------------------------------------------------
VIBRATO_CHORUS_STR = "Vibrato & Chorus"

# Best-effort DPI estimate for a 7" 1280x768 panel (~213 ppi), used only to
# size the Leslie LED spacing in real-world units. If you know your actual
# screen's DPI, adjust this constant to match -- there's no way for this
# script to measure it on its own.
ASSUMED_SCREEN_DPI = 213


def cm_to_px(cm: float) -> int:
    return round(cm / 2.54 * ASSUMED_SCREEN_DPI)


# ---------------------------------------------------------------------------
# UI scaling
# ---------------------------------------------------------------------------
# Every fixed-pixel size in this package (button widths, knob diameters,
# font points...) was designed against a REFERENCE_WIDTH x REFERENCE_HEIGHT
# canvas (matching the constants b3_up_controller.py already used). On the
# actual Raspberry Pi screen -- which may be smaller (e.g. the original
# official 7" touchscreen is 800x480, not 1280x768) -- the app runs
# fullscreen and only gets whatever real resolution the panel has. Without
# rescaling, widgets sized for 1280x768 simply overflow off the edge of a
# smaller screen.
#
# configure_ui_scale() detects the actual screen at startup and computes
# UI_SCALE accordingly; sc() scales any reference-design pixel value by it.
# This must run (and UI_SCALE must be set) *before* any widget is built.
#
# IMPORTANT for anyone importing from this module: UI_SCALE, WINDOW_WIDTH,
# WINDOW_HEIGHT, PRESET_BTN_WIDTH and PRESET_BTN_HEIGHT are all *reassigned*
# by configure_ui_scale() after this module has already been imported
# elsewhere. Never do `from .theme import PRESET_BTN_WIDTH` (etc.) at
# another module's top level -- that captures a frozen copy of whatever the
# value was at import time (the 1280x768 reference default), not the real,
# rescaled value. Always do `from . import theme` and read
# `theme.PRESET_BTN_WIDTH` at the point of use instead. Functions (sc,
# vintage_font, configure_ui_scale...) and PAL are safe to import directly:
# functions look up their own module's globals dynamically at call time,
# and PAL's attributes are set once and never reassigned.
REFERENCE_WIDTH = 1280
REFERENCE_HEIGHT = 768

UI_SCALE = 1.0

WINDOW_WIDTH  = REFERENCE_WIDTH
WINDOW_HEIGHT = REFERENCE_HEIGHT
PRESET_BTN_WIDTH  = round(WINDOW_WIDTH / 10)
PRESET_BTN_HEIGHT = 98


def configure_ui_scale(app: QApplication) -> float:
    """
    Detects the actual screen resolution and rescales WINDOW_WIDTH/HEIGHT
    and PRESET_BTN_WIDTH/HEIGHT to fit it, instead of assuming the
    1280x768 reference design size. Call this once, right after creating
    the QApplication and before constructing App/B3Gui.
    """
    global UI_SCALE, WINDOW_WIDTH, WINDOW_HEIGHT, PRESET_BTN_WIDTH, PRESET_BTN_HEIGHT

    screen = app.primaryScreen()
    if screen is None:
        logger.warning("No primary screen detected -- keeping UI_SCALE=1.0")
        return UI_SCALE

    size = screen.size()
    if ctl.is_running_on_raspberry_pi():
        # Fullscreen on the real hardware -- scale to whatever the actual
        # panel resolution is.
        UI_SCALE = min(size.width() / REFERENCE_WIDTH, size.height() / REFERENCE_HEIGHT)
    else:
        UI_SCALE = 1.0  # dev/demo window keeps the 1280x768 reference size

    WINDOW_WIDTH  = round(REFERENCE_WIDTH * UI_SCALE)
    WINDOW_HEIGHT = round(REFERENCE_HEIGHT * UI_SCALE)
    PRESET_BTN_WIDTH  = round((REFERENCE_WIDTH / 10) * UI_SCALE)
    PRESET_BTN_HEIGHT = round(98 * UI_SCALE)

    logger.info(
        "UI_SCALE=%.3f (detected screen %dx%d, reference %dx%d)",
        UI_SCALE, size.width(), size.height(), REFERENCE_WIDTH, REFERENCE_HEIGHT,
    )
    return UI_SCALE


def sc(px: float) -> int:
    """Scales a reference-design pixel value by the current UI_SCALE."""
    return max(1, round(px * UI_SCALE))


# ---------------------------------------------------------------------------
# Vintage colour palette
# ---------------------------------------------------------------------------
class PAL:
    ANTHRACITE_LIGHT = QColor("#3a3b3e")
    ANTHRACITE_MID   = QColor("#2a2b2d")
    ANTHRACITE_DARK  = QColor("#1b1c1e")
    SATIN_SHEEN      = QColor(255, 255, 255, 14)
    SATIN_STREAK     = QColor(0, 0, 0, 30)

    PANEL_BG     = QColor("#242427")   # dark neutral control panel
    PANEL_EDGE   = QColor("#101012")

    CREAM        = QColor("#f1e6cf")   # ivory -- used for ALL text
    CREAM_DIM    = QColor("#c9bd9e")

    BRASS        = QColor("#c9a24b")
    BRASS_DARK   = QColor("#8a6a26")

    AMBER        = QColor("#e8973a")   # "active" highlight
    AMBER_GLOW   = QColor(232, 151, 58, 140)

    LED_RED_ON   = QColor("#ff3b30")
    LED_RED_GLOW = QColor(255, 59, 48, 90)
    LED_RED_OFF  = QColor("#3a0f0c")
    LED_GREEN_ON   = QColor("#3ee23e")
    LED_GREEN_GLOW = QColor(62, 226, 62, 90)
    LED_GREEN_OFF  = QColor("#0f3a0f")
    LED_BEZEL    = QColor("#141110")

    DRAWBAR_UNIFORM = QColor("#dcd6c6")  # ivory drawbars (inactive preset)
    DRAWBAR_ACTIVE  = QColor("#232326")  # dark anthracite drawbars (active preset)
    DRAWBAR_SLOT    = QColor("#131213")
