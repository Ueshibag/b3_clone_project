"""
b3_gui/app.py

App: the top-level window (anthracite background + welcome overlay + the
B3Gui tab view). _MockController: a lightweight stand-in for
ctl.B3Controller, used only for `--demo` visual testing without any
Hammond hardware attached.
"""

from __future__ import annotations

import logging
import os

from PySide6.QtCore import QTimer
from PySide6.QtGui import QPixmap
from PySide6.QtWidgets import QApplication, QWidget, QLabel, QVBoxLayout

import b3_up_controller as ctl  # noqa: E402

from . import theme  # WINDOW_WIDTH/HEIGHT are reassigned after import --
                      # always read them as theme.WINDOW_WIDTH, never
                      # `from .theme import WINDOW_WIDTH` (see theme.py).
from .theme import PAL
from .paths import BASE_DIR
from .common_widgets import AnthraciteBackground
from .gui import B3Gui
from .swipe_navigator import SwipeNavigator

logger = logging.getLogger("b3clone")


class App(QWidget):
    """Top-level window: anthracite satin background + the B3Gui tab view on top."""

    def __init__(self, ctrl: "ctl.B3Controller") -> None:
        super().__init__()
        self.setWindowTitle("B3 Clone")

        self._background = AnthraciteBackground(self)
        self._welcome_overlay = None
        self.gui = B3Gui(controller=ctrl, parent=self)
        # B3Gui n'est plus un QTabWidget (voir gui.py) -- transparence
        # appliquee directement sur lui-meme, pas sur "QTabWidget" (regle
        # devenue sans effet depuis le retrait des onglets).
        self.gui.setStyleSheet(self.gui.styleSheet() + "\nB3Gui { background: transparent; }")

        outer = QVBoxLayout(self)
        outer.setContentsMargins(0, 0, 0, 0)
        outer.addWidget(self.gui)

        # Swipe n'importe ou sur l'ecran (remplace les onglets Registrations/
        # System) -- meme mecanisme que le Pi lower, installe sur `self`
        # (widget racine) pour etre actif sur toute la fenetre, widgets
        # enfants compris. Voir swipe_navigator.py et decision utilisateur.
        self._swipe_navigator = SwipeNavigator(self.gui.stacked_widget)
        self.installEventFilter(self._swipe_navigator)

        if ctl.is_running_on_raspberry_pi():
            self.showFullScreen()
        else:
            self.resize(theme.WINDOW_WIDTH, theme.WINDOW_HEIGHT)
            self._center_on_screen()

        self._show_welcome_overlay()
        logger.info("App initialized", extra={"class_name": self.__class__.__name__})

    def _show_welcome_overlay(self) -> None:
        overlay = QLabel(self)
        overlay.setGeometry(self.rect())
        overlay.setStyleSheet(f"background-color: {PAL.ANTHRACITE_DARK.name()};")
        overlay.setPixmap(QPixmap(os.path.join(BASE_DIR, "images", "welcome.png")))
        overlay.setScaledContents(True)
        overlay.show()
        overlay.raise_()
        self._welcome_overlay = overlay
        QTimer.singleShot(3000, self._hide_welcome_overlay)

    def _hide_welcome_overlay(self) -> None:
        if self._welcome_overlay is not None:
            self._welcome_overlay.deleteLater()
            self._welcome_overlay = None

    def _center_on_screen(self) -> None:
        screen = QApplication.primaryScreen().availableGeometry()
        x = (screen.width() - theme.WINDOW_WIDTH) // 2
        y = (screen.height() - theme.WINDOW_HEIGHT) // 2
        self.move(max(0, x), max(0, y))

    def resizeEvent(self, event) -> None:
        self._background.setGeometry(self.rect())
        if self._welcome_overlay is not None:
            self._welcome_overlay.setGeometry(self.rect())
        super().resizeEvent(event)


class _MockController:
    """
    Same public surface as ctl.B3Controller that the GUI touches, without
    opening MIDI/GPIO/ALSA hardware. Only for `--demo` visual testing.
    """

    def __init__(self) -> None:
        self.volume_value = 75
        self.reverb_value = 40
        self.overdrive_value = 20
        self.upper_dbars_value = ctl.UPPER_DRAWBARS_SETTINGS[0]
        self.lower_dbars_value = ctl.LOWER_DRAWBARS_SETTINGS[0]
        self.vibrato_chorus_program = ctl.V3
        self.gui = None

    def set_gui(self, gui) -> None:
        self.gui = gui

    def get_upper_dbars_value(self) -> str:
        return self.upper_dbars_value

    def get_lower_dbars_value(self) -> str:
        return self.lower_dbars_value
