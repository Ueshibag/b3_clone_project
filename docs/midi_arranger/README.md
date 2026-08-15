# docs/midi_arranger/

Documentation de conception du sous-système arrangeur — transversale aux
deux Pi (protocole OSC, format des styles), donc placée ici plutôt que
dupliquée ou arbitrairement rangée d'un seul côté.

- `spec_detecteur_accords.md` — spécification du détecteur d'accords
  (`chord_detector`)
- `spec_bibliotheque_styles.md` — format des styles (`style.json`,
  patterns MIDI, `roles.json`)
- `architecture_arrangeur.mermaid` — diagramme d'architecture du moteur
- `decisions.md` — décisions de conception actées au fil du projet
- `sty_conversion_workflow.md` — flux détaillé (en anglais) de conversion
  d'un fichier `.STY` Yamaha vers notre format de style
