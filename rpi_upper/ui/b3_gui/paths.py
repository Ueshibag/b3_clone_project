"""
b3_gui/paths.py

Central place for BASE_DIR -- the project root directory (where
b3_up_gui_pyside.py, fonts/, images/ and logging.conf all live) -- so every
module in this package can find fonts/images without recomputing __file__
based paths itself. That recomputation would silently break: __file__
inside a submodule points at the submodule's own location (b3_gui/...),
not the top-level script's directory, which is exactly the kind of bug
that would only surface as "font/image not found" on deployment.
"""

from pathlib import Path

# This file lives one level below the project root (inside the b3_gui/
# package), so the project root is simply its own parent's parent.
BASE_DIR = Path(__file__).resolve().parent.parent
