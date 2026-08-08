"""
dashboard_ui/vintage/theme.py

Palette couleur, police et système d'échelle -- copie adaptée de
b3_gui/theme.py (voir ce fichier pour les notes de conception d'origine) :
même look vintage Hammond B3, sans la dépendance au contrôleur de l'orgue
(ce paquet est un programme séparé, sur le second Raspberry Pi).
"""

from __future__ import annotations

import logging
import os
from typing import Optional

from PySide6.QtGui import QColor, QFont, QFontDatabase
from PySide6.QtWidgets import QApplication

from .paths import BASE_DIR

logger = logging.getLogger("dashboard_ui")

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
        "Police vintage introuvable a %s -- repli sur une police generique. "
        "Copier le dossier fonts/ du GUI de l'orgue a cote de ce script pour "
        "le rendu voulu.", _FONT_PATH,
    )
    _vintage_font_family = "DejaVu Sans"
    return _vintage_font_family


def vintage_font(size: int, bold: bool = False, tracking: int = 0) -> QFont:
    family = _ensure_vintage_font_loaded()
    font = QFont(family, size)
    if bold:
        font.setWeight(QFont.Weight.Bold)
    if tracking:
        font.setLetterSpacing(QFont.SpacingType.PercentageSpacing, tracking)
    return font


# ---------------------------------------------------------------------------
# Echelle UI (voir b3_gui/theme.py pour l'explication complete du mecanisme)
# ---------------------------------------------------------------------------
REFERENCE_WIDTH = 1280
REFERENCE_HEIGHT = 768

UI_SCALE = 1.0
WINDOW_WIDTH = REFERENCE_WIDTH
WINDOW_HEIGHT = REFERENCE_HEIGHT


def _is_running_on_raspberry_pi() -> bool:
    try:
        with open("/proc/cpuinfo") as f:
            return "Raspberry Pi" in f.read() or "BCM" in f.read()
    except OSError:
        return False


def should_run_fullscreen() -> bool:
    """Vrai sur un vrai Raspberry Pi, ou si DASHBOARD_FULLSCREEN=1 est force
    (utile pour tester le mode kiosque en dev/desktop) -- meme condition que
    celle utilisee par configure_ui_scale() pour rester coherent."""
    return _is_running_on_raspberry_pi() or os.environ.get("DASHBOARD_FULLSCREEN") == "1"


def configure_ui_scale(app: QApplication) -> float:
    """Detecte la resolution reelle de l'ecran et recalcule UI_SCALE (et
    WINDOW_WIDTH/HEIGHT) en consequence -- a appeler une fois juste apres la
    creation de QApplication, avant de construire la fenetre principale."""
    global UI_SCALE, WINDOW_WIDTH, WINDOW_HEIGHT

    screen = app.primaryScreen()
    if screen is None:
        logger.warning("Aucun ecran principal detecte -- UI_SCALE reste a 1.0")
        return UI_SCALE

    size = screen.size()
    if should_run_fullscreen():
        UI_SCALE = min(size.width() / REFERENCE_WIDTH, size.height() / REFERENCE_HEIGHT)
    else:
        UI_SCALE = 1.0

    WINDOW_WIDTH = round(REFERENCE_WIDTH * UI_SCALE)
    WINDOW_HEIGHT = round(REFERENCE_HEIGHT * UI_SCALE)

    logger.info(
        "UI_SCALE=%.3f (ecran detecte %dx%d, reference %dx%d)",
        UI_SCALE, size.width(), size.height(), REFERENCE_WIDTH, REFERENCE_HEIGHT,
    )
    return UI_SCALE


def sc(px: float) -> int:
    return max(1, round(px * UI_SCALE))


# ---------------------------------------------------------------------------
# Palette vintage (identique a b3_gui/theme.py -- meme instrument, meme look)
# ---------------------------------------------------------------------------
class PAL:
    ANTHRACITE_LIGHT = QColor("#3a3b3e")
    ANTHRACITE_MID = QColor("#2a2b2d")
    ANTHRACITE_DARK = QColor("#1b1c1e")
    SATIN_SHEEN = QColor(255, 255, 255, 14)
    SATIN_STREAK = QColor(0, 0, 0, 30)

    PANEL_BG = QColor("#242427")
    PANEL_EDGE = QColor("#101012")

    CREAM = QColor("#f1e6cf")
    CREAM_DIM = QColor("#c9bd9e")

    BRASS = QColor("#c9a24b")
    BRASS_DARK = QColor("#8a6a26")

    AMBER = QColor("#e8973a")
    AMBER_GLOW = QColor(232, 151, 58, 140)

    LED_RED_ON = QColor("#ff3b30")
    LED_RED_GLOW = QColor(255, 59, 48, 90)
    LED_RED_OFF = QColor("#3a0f0c")
    LED_GREEN_ON = QColor("#3ee23e")
    LED_GREEN_GLOW = QColor(62, 226, 62, 90)
    LED_GREEN_OFF = QColor("#0f3a0f")
    LED_BEZEL = QColor("#141110")

    DRAWBAR_UNIFORM = QColor("#dcd6c6")
    DRAWBAR_ACTIVE = QColor("#232326")
    DRAWBAR_SLOT = QColor("#131213")
