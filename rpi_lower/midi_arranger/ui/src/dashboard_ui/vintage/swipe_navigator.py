"""
dashboard_ui/vintage/swipe_navigator.py

Navigation par swipe plein écran entre les pages d'un QStackedWidget --
balayer n'importe où sur l'écran tactile (pas une zone dédiée) fait avancer/
reculer d'une page. Voir décision utilisateur : l'écran 7" est petit, les
widgets de changement de page (flèches, onglets) prendraient une place
précieuse mieux utilisée par des boutons larges.

Validé au préalable dans un prototype isolé (swipe_poc.py) avant intégration
ici -- même mécanisme, sans changement de logique.
"""

from __future__ import annotations

from PySide6.QtCore import QEvent, QObject, QPoint
from PySide6.QtWidgets import QStackedWidget

# Déplacement horizontal minimal (pixels) pour compter comme un swipe --
# valeur de départ à affiner empiriquement sur le vrai écran tactile (voir
# décision utilisateur).
SWIPE_THRESHOLD_PX = 80


class SwipeNavigator(QObject):
    """Filtre d'événements à installer sur le widget racine (couvre alors
    toute la surface, widgets enfants compris) -- swipe gauche = page
    suivante, swipe droite = page précédente. Ne consomme jamais les
    événements (renvoie toujours False) : les clics sur les widgets restent
    inchangés, y compris pour un swipe qui démarre sur un bouton (un
    QAbstractButton ne déclenche clicked() que si le relâchement est encore
    dans ses limites -- rien à gérer explicitement pour ce cas ici)."""

    def __init__(self, stacked: QStackedWidget, parent: QObject | None = None) -> None:
        super().__init__(parent)
        self._stacked = stacked
        self._press_pos: QPoint | None = None

    def eventFilter(self, obj: QObject, event: QEvent) -> bool:
        if event.type() == QEvent.Type.MouseButtonPress:
            self._press_pos = event.position().toPoint()
            return False

        if event.type() == QEvent.Type.MouseButtonRelease and self._press_pos is not None:
            release_pos = event.position().toPoint()
            dx = release_pos.x() - self._press_pos.x()
            self._press_pos = None

            if abs(dx) >= SWIPE_THRESHOLD_PX:
                current = self._stacked.currentIndex()
                count = self._stacked.count()
                if dx < 0:  # swipe vers la gauche -> page suivante
                    self._stacked.setCurrentIndex(min(current + 1, count - 1))
                else:  # swipe vers la droite -> page précédente
                    self._stacked.setCurrentIndex(max(current - 1, 0))

        return False
