"""
dashboard_ui/overlays.py

Ecrans plein cadre Welcome / Shutting down / Bye du Pi lower -- memes images
et meme mecanisme que le Pi upper (QLabel enfant de la fenetre principale,
pas de QSplashScreen : peu fiable sous Wayland/labwc).

L'overlay suit la taille de son parent : la fenetre principale doit appeler
`overlay.fit_to_parent()` dans son resizeEvent (showFullScreen() ne
redimensionne pas de facon synchrone).
"""

from __future__ import annotations

import logging
from pathlib import Path
from typing import Optional

from PySide6.QtCore import QTimer
from PySide6.QtGui import QPixmap
from PySide6.QtWidgets import QLabel, QWidget

logger = logging.getLogger("dashboard_ui")

WELCOME_IMAGE = "welcome.png"
SHUTTING_DOWN_IMAGE = "shutting_down.png"
BYE_IMAGE = "bye.png"

SCREEN_DURATION_MS = 3000
BACKGROUND_COLOR = "#1b1c1e"  # anthracite sombre (PAL.ANTHRACITE_DARK)


def find_images_dir() -> Optional[Path]:
    """Cherche le dossier images/ : d'abord a cote de ce package, puis dans
    le dossier parent (racine du projet). None si introuvable."""
    here = Path(__file__).resolve().parent
    for candidate in (here / "images", here.parent / "images"):
        if (candidate / WELCOME_IMAGE).exists():
            return candidate
    return None


class ScreenOverlay(QLabel):
    """Image plein cadre posee au-dessus de tout le contenu de la fenetre."""

    def __init__(self, parent: QWidget, images_dir: Optional[Path] = None) -> None:
        super().__init__(parent)
        self._images_dir = images_dir if images_dir is not None else find_images_dir()
        if self._images_dir is None:
            logger.warning("Dossier images/ introuvable : ecrans Welcome/Bye indisponibles")
        self.setStyleSheet(f"background-color: {BACKGROUND_COLOR};")
        self.setScaledContents(True)
        self.hide()

    def fit_to_parent(self) -> None:
        parent = self.parentWidget()
        if parent is not None:
            self.setGeometry(parent.rect())

    def show_image(self, name: str) -> None:
        if self._images_dir is not None:
            pixmap = QPixmap(str(self._images_dir / name))
            if pixmap.isNull():
                logger.warning("Image %s illisible dans %s", name, self._images_dir)
            else:
                self.setPixmap(pixmap)
        self.fit_to_parent()
        self.show()
        self.raise_()

    def show_for(self, name: str, duration_ms: int = SCREEN_DURATION_MS,
                 then=None) -> None:
        """Affiche `name` pendant duration_ms, puis appelle `then` (si fourni)."""
        self.show_image(name)
        if then is not None:
            QTimer.singleShot(duration_ms, then)

    def hide_after(self, duration_ms: int) -> None:
        QTimer.singleShot(duration_ms, self.hide)
