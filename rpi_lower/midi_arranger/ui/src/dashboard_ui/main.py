"""Point d'entrée de l'interface de contrôle (RPi5 #2)."""
from __future__ import annotations

import argparse
import logging
import sys

from PySide6.QtWidgets import QApplication

from .vintage import theme
from .main_window import ArrangerWindow


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Dashboard rythme/arrangeur (RPi lower)")
    parser.add_argument("--engine-host", default="127.0.0.1",
                         help="IP du RPi upper (moteur) -- utiliser l'IP ethernet du lien "
                              "direct entre les deux Pi, pas l'IP WiFi")
    parser.add_argument("--engine-port", type=int, default=9000,
                         help="Port OSC d'écoute des commandes côté moteur")
    parser.add_argument("--listen-port", type=int, default=9001,
                         help="Port OSC local d'écoute du statut renvoyé par le moteur")
    return parser.parse_args()


def configure_logging() -> None:
    """Meme format que le Pi upper (logging.conf). Ecrit sur stdout :
    runar.sh redirige stdout/stderr vers $AR_LOG_FILE, qui devient ainsi le
    fichier de log unique de ce Pi (avec les tracebacks et messages Qt).
    StreamHandler vide son tampon a chaque message : rien n'est perdu si le
    Pi s'eteint juste apres."""
    logging.basicConfig(
        level=logging.INFO,
        format="%(asctime)s %(levelname)s: %(message)s",
        datefmt="%Y-%m-%d %H:%M:%S",
        stream=sys.stdout,
    )


def main() -> None:
    configure_logging()
    args = parse_args()
    logging.getLogger("dashboard_ui").info(
        "=== dashboard_ui: startup (engine %s:%d) ===", args.engine_host, args.engine_port)

    app = QApplication(sys.argv)
    theme.configure_ui_scale(app)  # doit tourner avant toute construction de widget

    window = ArrangerWindow(
        engine_host=args.engine_host,
        engine_port=args.engine_port,
        listen_port=args.listen_port,
    )
    if theme.should_run_fullscreen():
        # Vrai plein ecran (pas de decorations de fenetre ajoutees par le
        # gestionnaire de fenetres) -- resize()+show() seul peut laisser une
        # barre de titre deborder l'ecran physique verticalement.
        window.showFullScreen()
    else:
        window.resize(theme.WINDOW_WIDTH, theme.WINDOW_HEIGHT)
        window.show()
    sys.exit(app.exec())


if __name__ == "__main__":
    main()
