# chord_detector_replay

Valide `ChordAnalyzer` (exactement le même code qu'utilise `arranger_engine`
en production, `ChordTemplateLibrary::built_in_default()`) contre un corpus
de cas de test texte, sans clavier physique ni virtuel (VMPK), sans ALSA, ni
interface graphique.

## Usage

```
chord_detector_replay <fichier_corpus.txt>
```

Code de sortie : `0` si tous les cas passent, `1` sinon -- utilisable dans un
script ou un hook CI.

## Format du corpus

Un accord "en bloc" par ligne :

```
<nom_attendu>  <note_midi_1> <note_midi_2> [note_midi_3 ...]
```

- `<nom_attendu>` : ce que `Chord::to_string()` doit produire, dans la même
  notation que l'affichage réel (ex. `Cm`, `Fmaj7`, `Dm7/G` pour un slash).
- Les notes suivantes sont des numéros MIDI (0-127) -- la note la plus grave
  détermine la basse, comme au clavier réel.
- Lignes vides et lignes commençant par `#` ignorées.

## Corpus fourni

`corpus/jazz_complet.txt` : 252 cas (21 qualités d'accord x 12 fondamentales,
position fondamentale), généré par `corpus/generate_corpus.py` à partir des
mêmes tables que `chord_template.cpp`/`chord.cpp` -- régénérer après toute
modification de ces tables :

```
python3 corpus/generate_corpus.py
```

## Exemple

```
$ ./chord_detector_replay corpus/jazz_complet.txt
...
252/252 réussis
```
