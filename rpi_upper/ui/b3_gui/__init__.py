"""
b3_gui -- PySide6 view package for the Hammond B3 clone dashboard.

Re-exports the public API so external code doesn't need to know how this
package is organised internally:

    from b3_gui import App, B3Gui, _MockController
    from b3_gui.theme import configure_ui_scale, _ensure_vintage_font_loaded
"""

from .app import App, _MockController
from .gui import B3Gui

__all__ = ["App", "B3Gui", "_MockController"]
