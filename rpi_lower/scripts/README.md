# rpi_lower/scripts/

Scripts propres à ce Pi :

- `deploy_lower.sh` — déploiement COMPLET (délègue à `deploy_ui.sh`) --
  rôle équivalent à `rpi_upper/scripts/deploy_upper.sh`, à utiliser pour un
  premier déploiement ou après un changement quelconque côté ce Pi.
- `deploy_ui.sh` — synchronise `midi_arranger/ui/` vers le RPi5 #2,
  installe ses dépendances Python, et déploie `ar_lib.sh`/`runar.sh`/
  `stopar.sh` dans `/usr/local/bin` (sudo).
- `ar_lib.sh` — fonctions partagées par `runar.sh`/`stopar.sh` (log,
  attente de démarrage, arrêt avec escalade SIGKILL). À sourcer, pas à
  exécuter directement.
- `runar.sh` — lance le dashboard PySide6 de contrôle de l'arrangeur.
  Arrête proprement une éventuelle instance déjà en cours avant de
  relancer.
- `stopar.sh` — arrête proprement le dashboard lancé par `runar.sh`.
- `rc.local` — démarre `runar.sh` automatiquement au boot (même principe
  que `rpi_upper/scripts/rc.local` pour `runb3.sh`).

`ar_lib.sh`, `runar.sh` et `stopar.sh` sont déployés ensemble dans
`/usr/local/bin` par `deploy_ui.sh` (même répertoire que
`b3_lib.sh`/`runb3.sh`/`stopb3.sh` sur le RPi upper, et pour la même
raison : invoqués par `rc.local` au démarrage et par un service systemd à
l'extinction, qui n'ont aucune notion de l'emplacement du dépôt cloné --
il leur faut un chemin absolu stable). Suppose un sudo sans mot de passe
déjà configuré pour l'utilisateur `pi` (même hypothèse implicite que côté
RPi upper).

**Installation système, à faire une fois manuellement sur un Pi neuf**
(non automatisée par `deploy_ui.sh`, même pratique que côté RPi upper) :

```bash
sudo cp rc.local /etc/rc.local && sudo chmod +x /etc/rc.local
sudo cp ../config/stopar.service /etc/systemd/system/
sudo systemctl enable stopar.service
```

