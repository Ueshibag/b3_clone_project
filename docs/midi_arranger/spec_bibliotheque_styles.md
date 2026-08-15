# Format de la bibliothèque de styles — Arrangeur MIDI jazz

## 1. Objectifs de conception

- **Lisible et éditable** sans outil propriétaire (JSON + fichiers MIDI standards, éditables dans n'importe quel séquenceur/DAW).
- **Réharmonisable en temps réel** : les patterns basse/guitare/piano/cordes ne stockent pas des hauteurs absolues mais des **rôles harmoniques** (fondamentale, tierce, quinte...), transposés/réinterprétés selon l'accord détecté.
- **Testable indépendamment** de l'arrangeur complet : un style doit pouvoir être chargé, validé et "joué" hors ligne (sans clavier, sans réseau, sans audio) via un simple outil en ligne de commande.
- **Versionnable proprement** avec git (diff lisible sur le JSON, fichiers MIDI en binaire mais petits et stables).

## 2. Arborescence d'une bibliothèque de styles

```
styles/
├── jazz_swing_medium/
│   ├── style.json                 # manifeste (métadonnées + références aux patterns)
│   ├── patterns/
│   │   ├── intro_a.mid
│   │   ├── intro_a.roles.json
│   │   ├── main_a.mid
│   │   ├── main_a.roles.json
│   │   ├── main_b.mid
│   │   ├── main_b.roles.json
│   │   ├── fill_a.mid
│   │   ├── fill_a.roles.json
│   │   ├── fill_b.mid
│   │   ├── fill_b.roles.json
│   │   ├── break_a.mid
│   │   ├── break_a.roles.json
│   │   ├── ending_a.mid
│   │   └── ending_a.roles.json
├── jazz_bossa/
│   └── ...
├── jazz_ballad/
│   └── ...
```

Chaque style est un dossier autonome. Un pattern = **un fichier MIDI standard** (une piste par instrument : batterie, basse, guitare, piano, cordes) + **un fichier JSON compagnon** qui décrit, pour chaque piste, comment réinterpréter ses notes.

## 3. Manifeste de style (`style.json`)

```json
{
  "id": "jazz_swing_medium",
  "name": "Swing Medium",
  "genre": "jazz",
  "time_signature": "4/4",
  "tempo_range": { "min": 100, "max": 180, "default": 132 },
  "swing_ratio": 0.62,
  "sections": {
    "intro":  ["intro_a"],
    "main":   ["main_a", "main_b"],
    "fill":   ["fill_a", "fill_b"],
    "break":  ["break_a"],
    "ending": ["ending_a"]
  },
  "instruments": {
    "drums":   { "channel": 10, "program": null, "soundfont_preset": "jazz_kit_brushes" },
    "bass":    { "channel": 2,  "program": 33 },
    "guitar":  { "channel": 3,  "program": 27 },
    "piano":   { "channel": 4,  "program": 0 },
    "strings": { "channel": 5,  "program": 49 }
  }
}
```

- `sections.main` liste **plusieurs variantes** (A, B...) parmi lesquelles le moteur alterne pour éviter la répétition mécanique.
- `fill` et `break` sont piochés aléatoirement (pool pondéré) toutes les N mesures ou sur commande utilisateur.

## 4. Format d'un pattern : MIDI + rôles

Le fichier `.mid` contient les notes **telles que jouées sur un accord de référence** (ex. Cmaj7), une piste par instrument. Le fichier `.roles.json` associé indique, pour chaque note (ou plage de notes), son rôle harmonique et ses paramètres d'humanisation :

```json
{
  "reference_chord": "Cmaj7",
  "tracks": {
    "bass": {
      "mode": "chord_relative",
      "default_role": "root",
      "note_roles": {
        "36": "root",
        "40": "third",
        "43": "fifth",
        "47": "seventh"
      },
      "humanize": {
        "timing_jitter_ms": [-12, 8],
        "velocity_jitter": [-10, 6],
        "ghost_note_probability": 0.15
      }
    },
    "guitar": {
      "mode": "chord_relative_voicing",
      "voicing_style": "drop2",
      "humanize": {
        "timing_jitter_ms": [-15, 15],
        "velocity_jitter": [-15, 10],
        "strum_spread_ms": [5, 25]
      }
    },
    "drums": {
      "mode": "absolute",
      "humanize": {
        "timing_jitter_ms": [-6, 6],
        "velocity_jitter": [-12, 8],
        "hihat_open_probability": 0.08,
        "ghost_snare_probability": 0.2
      }
    },
    "piano": {
      "mode": "chord_relative_voicing",
      "voicing_style": "rootless_A",
      "humanize": { "timing_jitter_ms": [-10, 10], "velocity_jitter": [-10, 10] }
    },
    "strings": {
      "mode": "chord_relative_pad",
      "humanize": { "timing_jitter_ms": [-5, 5], "velocity_jitter": [-6, 6] }
    }
  }
}
```

### Rôles harmoniques disponibles (`note_roles` / voicings)
`root, third, fifth, seventh, ninth, eleventh, thirteenth, chromatic_approach, chord_tone_nearest`

Pour piano/guitare/cordes, plutôt que noter rôle par rôle, on utilise des **styles de voicing** prédéfinis (`rootless_A`, `rootless_B`, `drop2`, `shell_3_7`...) : un module dédié calcule les hauteurs à partir de l'accord détecté + du voicing précédent (pour un mouvement de voix fluide, sans sauts disgracieux d'un accord à l'autre).

La batterie reste en `mode: absolute` (indépendante de l'accord).

## 5. Découpage modulaire (aligné sur la testabilité demandée)

| Module | Entrée | Sortie | Testable isolément |
|---|---|---|---|
| **StyleLoader** | dossier `styles/xxx/` | structure `Style` en mémoire | ✅ Unit test : charger un style de test, vérifier schéma, détecter fichiers manquants/JSON invalide |
| **VoicingEngine** | rôle/voicing + accord détecté + voicing précédent | liste de hauteurs MIDI | ✅ Unit test table-driven : (Cmaj7, rootless_A) → notes attendues, sans dépendre du reste |
| **ChordDetector** | flux de Note On/Off (canal Lower) | accord courant (fondamentale + qualité) | ✅ Unit test : rejouer une séquence Note On/Off enregistrée → vérifier accord détecté, sans MIDI réel ni réseau |
| **HumanizeEngine** | événement MIDI + paramètres humanize | événement MIDI perturbé | ✅ Unit test statistique : jitter reste dans les bornes sur N tirages |
| **PatternSequencer** | Style + section active + tempo + accord courant | flux MIDI de sortie (horodaté) | ✅ Test d'intégration局: donner un style factice + accord fixe, capturer la sortie MIDI, comparer à un fichier de référence |
| **TransportFSM** (start/stop/fill/break) | commandes (start, stop, fill...) | changements de section synchronisés sur la fin du **pattern** en cours (PAS la mesure -- un pattern "main" peut représenter plusieurs mesures, ex. 4, 8, voire 12 pour un style blues 12 mesures ; couper en plein milieu casserait la ligne de basse/batterie en cours. Décision confirmée explicitement, voir conversation de debug du bouton STOP) | ✅ Unit test : simuler une commande "stop" en milieu de pattern → vérifier que la séquence d'ending démarre au terme du pattern en cours, pas avant |
| **OscControlServer** | messages OSC | appels sur TransportFSM | ✅ Testable avec un simple script Python (`python-osc`) qui envoie des messages, sans lancer PySide6 |
| **AudioOutputBridge** (vers FluidSynth/PipeWire) | flux MIDI de sortie | notes envoyées au synthé | Testable via port MIDI virtuel (`pw-link` vers un port de capture) |

Chaque module ci-dessus sera une **bibliothèque statique C++ indépendante**, avec ses propres tests (GoogleTest ou Catch2), compilable et exécutable **sur le desktop**, sans RPi, sans carte son, sans clavier MIDI réel. Un outil CLI `style_player_cli` permettra de charger un style, simuler un accord et un tempo, et écrire le résultat dans un fichier MIDI standard — vérifiable à l'oreille dans n'importe quel lecteur, indépendamment de l'intégration RPi.

## 6. Outils de test proposés

- `style_validate <dossier_style>` — vérifie schéma JSON, cohérence des rôles avec les notes du MIDI, présence de tous les fichiers référencés.
- `style_player_cli --style jazz_swing_medium --chord Cmaj7 --tempo 132 --section main_a --bars 8 --out preview.mid` — génère un aperçu audible sans aucune dépendance matérielle.
- `chord_detector_replay <fichier_events.json>` — rejoue une séquence Note On/Off enregistrée et affiche les accords détectés, pour valider le détecteur indépendamment du reste.
- Script Python `osc_probe.py` — envoie des commandes OSC (`start`, `stop`, `set_tempo`, `toggle_instrument`) pour tester le `TransportFSM` sans l'UI PySide6.

---

Ce format et ce découpage permettent de développer et valider chaque brique séparément sur le desktop, avant tout déploiement sur les RPi5.
