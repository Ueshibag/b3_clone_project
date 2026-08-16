# scripts/

Scripts transversaux, qui touchent aux deux Pi ou ne sont propres à aucun
en particulier :

- `generate_styles_catalog.py` — lit `rpi_upper/midi_arranger/styles/`,
  écrit `rpi_lower/midi_arranger/ui/src/dashboard_ui/styles_catalog.json`.
  À relancer après tout ajout/modification de style, avant déploiement du
  dashboard.
- `osc_probe.py` — envoie des commandes OSC à l'arrangeur pour tester
  manuellement sans passer par le GUI (`python osc_probe.py start`)
- `isolate_channel.py` — extrait un seul canal MIDI (0-15) d'un fichier
  `.mid`, pour l'écoute de vérification lors de la conversion d'un
  fichier `.STY` (voir `docs/midi_arranger/sty_conversion_workflow.md`)
- `audition_channels.sh` — détecte automatiquement les canaux MIDI
  utilisés dans un fichier et les fait écouter un par un via FluidSynth
  (s'appuie sur `isolate_channel.py`)
- `build_all_sections.py` — découpe un style Yamaha converti en `.mid` par
  section + `roles.json`, à partir de `sections.txt` et d'une config
  `instruments.json` (voir `docs/midi_arranger/sty_conversion_workflow.md`)
- `scaffold_instruments.py` — génère un squelette `instruments.json` à
  partir des canaux détectés dans le CSV, à renommer/ajuster plutôt qu'à
  écrire de zéro
