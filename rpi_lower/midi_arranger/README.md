# rpi_lower/midi_arranger/

Sous-système arrangeur automatique, côté interface (tourne sur ce Pi).

- `ui/` — GUI PySide6 (rythme/tempo/style/volumes), style vintage Hammond
  B3, communique avec `rpi_upper/midi_arranger/engine/` via OSC. Anciennement
  `dashboard_ui/`. Voir `ui/README.md`.
