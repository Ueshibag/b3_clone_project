"""
dashboard_ui/vintage/nav_display.py

Sélecteur "autoradio" vintage : un afficheur 7-segments montrant le nom de
l'élément courant, encadré de deux boutons < > pour naviguer dans une liste
-- utilisé pour la sélection famille de styles puis style dans la famille
(voir la décision utilisateur : navigation plutôt que menu déroulant/cases
à cocher).
"""

from __future__ import annotations

from typing import Optional, Sequence

from PySide6.QtCore import Signal
from PySide6.QtWidgets import QWidget, QHBoxLayout

from .theme import sc
from .control_buttons import GlyphButton
from .seven_segment import SevenSegmentDisplay
from .dot_matrix import DotMatrixDisplay


class NavigableDisplay(QWidget):
    """
    Affiche items[current_index] sur un afficheur de `digits` caractères
    (7-segments par défaut, ou matrice à points via `use_dot_matrix=True` --
    utile pour du texte libre, ex. noms de style, que le 7-segments ne peut
    pas toujours représenter fidèlement), avec deux boutons < > pour naviguer
    (rotation, pas de butée en fin de liste -- boucle naturellement).

    `on_change(new_index)` est appelé après chaque navigation.
    """

    changed = Signal(int)

    def __init__(self, items: Sequence[str], digits: int = 12,
                 caption: str = "", digit_min_size: tuple[int, int] = (18, 34),
                 margins: tuple[int, int, int, int] = (6, 5, 6, 5), spacing: int = 2,
                 use_dot_matrix: bool = False,
                 parent: Optional[QWidget] = None) -> None:
        super().__init__(parent)
        self._items: list[str] = list(items)
        self._index = 0

        outer = QHBoxLayout(self)
        outer.setContentsMargins(0, 0, 0, 0)
        outer.setSpacing(sc(10))

        self._btn_prev = GlyphButton("chevron_left", size=(64, 64))
        self._btn_next = GlyphButton("chevron_right", size=(64, 64))
        if use_dot_matrix:
            self._display = DotMatrixDisplay(
                chars=digits, cell_size=(sc(digit_min_size[0]), sc(digit_min_size[1])),
                margins=tuple(sc(m) for m in margins), spacing=sc(spacing),
                # Texte libre (noms de famille/style, ex. "Blues & Soul",
                # "Barry Disco") -- pas de la notation d'accord : il faut
                # l'alphabet minuscule complet, pas le sous-ensemble
                # chord-specific (voir dot_matrix.py, _TEXT_SPECIAL).
                glyph_mode="text",
            )
        else:
            self._display = SevenSegmentDisplay(
                digits=digits, digit_min_size=(sc(digit_min_size[0]), sc(digit_min_size[1])),
                margins=tuple(sc(m) for m in margins), spacing=sc(spacing),
            )

        self._btn_prev.clicked.connect(self._go_previous)
        self._btn_next.clicked.connect(self._go_next)

        outer.addWidget(self._btn_prev)
        outer.addWidget(self._display, 1)
        outer.addWidget(self._btn_next)

        self._refresh()

    def set_items(self, items: Sequence[str], reset_to_first: bool = True) -> None:
        """Remplace la liste (ex. les styles d'une nouvelle famille) --
        revient au premier élément par défaut, comme demandé."""
        self._items = list(items)
        self._index = 0 if reset_to_first else min(self._index, max(0, len(self._items) - 1))
        self._refresh()

    def current_index(self) -> int:
        return self._index

    def current_item(self) -> Optional[str]:
        return self._items[self._index] if self._items else None

    def set_current_index(self, index: int) -> None:
        if self._items and 0 <= index < len(self._items):
            self._index = index
            self._refresh()

    def _go_previous(self) -> None:
        if not self._items:
            return
        self._index = (self._index - 1) % len(self._items)
        self._refresh()
        self.changed.emit(self._index)

    def _go_next(self) -> None:
        if not self._items:
            return
        self._index = (self._index + 1) % len(self._items)
        self._refresh()
        self.changed.emit(self._index)

    def _refresh(self) -> None:
        text = self._items[self._index] if self._items else ""
        self._display.set_text(text)
