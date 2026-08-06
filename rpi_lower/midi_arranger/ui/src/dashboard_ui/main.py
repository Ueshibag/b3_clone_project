"""Point d'entrée de l'interface de contrôle (RPi5 #2)."""
from __future__ import annotations

import sys

from PySide6.QtWidgets import QApplication

from .vintage import theme
from .main_window import ArrangerWindow


def main() -> None:
    app = QApplication(sys.argv)
    theme.configure_ui_scale(app)  # doit tourner avant toute construction de widget

    window = ArrangerWindow()
    window.resize(theme.WINDOW_WIDTH, theme.WINDOW_HEIGHT)
    window.show()
    sys.exit(app.exec())


if __name__ == "__main__":
    main()
