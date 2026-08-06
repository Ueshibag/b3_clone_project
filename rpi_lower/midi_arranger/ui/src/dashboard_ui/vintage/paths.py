"""
dashboard_ui/vintage/paths.py

BASE_DIR : dossier de dashboard_ui/src/dashboard_ui/, utilisé pour localiser
fonts/ de façon fiable quel que soit le répertoire de travail courant.
"""
from __future__ import annotations

from pathlib import Path

BASE_DIR = Path(__file__).resolve().parent.parent
