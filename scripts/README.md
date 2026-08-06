# scripts/

Scripts transversaux, qui touchent aux deux Pi ou ne sont propres à aucun
en particulier :

- `generate_styles_catalog.py` — lit `rpi_upper/midi_arranger/styles/`,
  écrit `rpi_lower/midi_arranger/ui/src/dashboard_ui/styles_catalog.json`.
  À relancer après tout ajout/modification de style, avant déploiement du
  dashboard.
- `osc_probe.py` — envoie des commandes OSC à l'arrangeur pour tester
  manuellement sans passer par le GUI (`python osc_probe.py start`)
