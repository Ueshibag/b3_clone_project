# rpi_lower/config/

Configuration système de ce Pi.

- `stopar.service` — unité systemd qui invoque `stopar.sh` à l'extinction/
  redémarrage (arrêt propre du dashboard). Voir `rpi_lower/scripts/
  README.md` pour l'installation (`systemctl enable`, une fois).
