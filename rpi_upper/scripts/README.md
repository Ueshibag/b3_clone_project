# rpi_upper/scripts/

Scripts propres à ce Pi :

- `deploy_engine.sh` — synchronise `midi_arranger/engine/` vers le RPi5 #1
  et build nativement dessus
- `setup_pipewire_routing.sh` — connecte les ports MIDI (Arduino Due) vers
  setBfree et l'arrangeur via `pw-link`

À compléter par toi (démarrage/arrêt setBfree, ttymidi).
