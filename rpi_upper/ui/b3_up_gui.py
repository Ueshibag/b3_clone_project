"""
b3_up_gui.py

Vintage-look PySide6 graphical interface for the Hammond B3 clone organ.

Drop-in visual replacement for ``b3_up_gui.py`` (which is built with
customtkinter). This file exposes the same public surface that
``b3_up_controller.B3Controller`` already talks to, so the controller needs
*no* changes to use this view instead of the customtkinter one:

    gui.volume_progress.set(float 0..1)
    gui.reverb_progress.set(float 0..1)
    gui.overdrive_progress.set(float 0..1)
    gui.update_upper_drawbars_display(str)
    gui.update_lower_drawbars_display(str)
    gui.update_vibrato_chorus_display(int midi_program)
    gui.unselect_all_upper_presets()
    gui.unselect_all_lower_presets()
    gui.destroy()

Run standalone for a visual dry run without any Hammond hardware attached:

    python3 b3_up_gui_pyside.py --demo

This file is now a thin entry point: the actual widgets/classes live in the
b3_gui/ package next to this script (see b3_gui/__init__.py for the full
design notes previously kept here, and each submodule's own docstring for
its specific contents). Kept at this exact path/filename because runb3.sh
invokes it directly by path -- only the internals moved, not the entry
point itself.
"""

from __future__ import annotations

import logging.config
import os
import sys

from PySide6.QtWidgets import QApplication

# Same logging setup as b3_up_gui.py: anchored to this script's own
# directory (BASE_DIR) rather than the current working directory, so it
# behaves identically whether launched from a terminal, a desktop shortcut,
# a systemd service, or anywhere else. Reuses the project's existing
# logging.conf (expected next to this script, same as for b3_up_gui.py) --
# nothing new to create if you already have that file in place.
BASE_DIR = os.path.dirname(os.path.abspath(__file__))
LOG_FILE = os.environ.get("B3_LOG_FILE", os.path.join(BASE_DIR, "logs", "b3_clone.log"))
os.makedirs(os.path.dirname(LOG_FILE), exist_ok=True)

logging.config.fileConfig(
    os.path.join(BASE_DIR, "logging.conf"),
    defaults={"logfile": LOG_FILE},
    disable_existing_loggers=False,
)

logger = logging.getLogger("b3clone")

import b3_up_controller as ctl  # noqa: E402  (after logging configuration, by prudence)

from b3_gui.app import App, _MockController  # noqa: E402
from b3_gui.theme import configure_ui_scale, _ensure_vintage_font_loaded  # noqa: E402

if __name__ == "__main__":
    app = QApplication(sys.argv)
    _ensure_vintage_font_loaded()
    configure_ui_scale(app)

    if "--demo" in sys.argv:
        controller = _MockController()
    else:
        controller = ctl.B3Controller()

    window = App(ctrl=controller)
    window.show()
    sys.exit(app.exec())
