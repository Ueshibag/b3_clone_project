# Détecteur d'accords — Conception

## 1. Principe général

Le détecteur reçoit en continu les Note On/Off du **clavier inférieur** (canal MIDI dédié) et doit produire, à chaque instant, l'accord "le plus probable" joué : fondamentale + qualité (+ éventuelle basse différente = accord "slash", fréquent en jazz).

Approche retenue : **template matching pondéré**, plutôt qu'un arbre de règles figées — plus robuste aux voicings incomplets typiques du jazz (ex. shell voicings 3+7 sans fondamentale ni quinte).

## 2. Séparation en deux modules (pour la testabilité)

| Module | Rôle | Dépendances |
|---|---|---|
| **ChordAnalyzer** (pur, sans état ni temps) | Étant donné un ensemble de classes de hauteur actives + une note de basse, renvoie la liste des accords candidats classés par score | Aucune — fonction pure, testable table-driven |
| **NoteHoldTracker** (avec état/temps) | Suit les Note On/Off réels, gère le debounce, la stabilité temporelle, l'hystérésis, et appelle `ChordAnalyzer` à chaque changement significatif | Dépend de `ChordAnalyzer`, testable avec un flux d'événements horodatés simulé (pas besoin de MIDI réel) |

Cette séparation permet de tester exhaustivement la logique harmonique (`ChordAnalyzer`) sans jamais toucher à une notion de temps réel ou de MIDI.

## 3. Bibliothèque de templates d'accords

Chaque template est un ensemble d'intervalles (en demi-tons depuis la fondamentale) avec un **poids** par intervalle (les notes structurantes — fondamentale, tierce, septième — pèsent plus que la quinte, souvent omise) :

| Qualité | Intervalles | Poids (root/3rd/5th/7th/ext) |
|---|---|---|
| Maj | 0, 4, 7 | 3, 3, 1 |
| Maj7 | 0, 4, 7, 11 | 3, 3, 1, 3 |
| 6 | 0, 4, 7, 9 | 3, 3, 1, 2 |
| Dom7 | 0, 4, 7, 10 | 3, 3, 1, 3 |
| Dom9 | 0, 4, 7, 10, 14 | 3, 3, 1, 3, 1.5 |
| Dom13 | 0, 4, 7, 10, 14, 21 | 3, 3, 1, 3, 1, 1 |
| Min | 0, 3, 7 | 3, 3, 1 |
| Min7 | 0, 3, 7, 10 | 3, 3, 1, 3 |
| Min6 | 0, 3, 7, 9 | 3, 3, 1, 2 |
| MinMaj7 | 0, 3, 7, 11 | 3, 3, 1, 3 |
| m7b5 (half-dim) | 0, 3, 6, 10 | 3, 3, 2, 3 |
| Dim7 | 0, 3, 6, 9 | 3, 3, 2, 2 |
| Aug | 0, 4, 8 | 3, 3, 2 |
| Sus4 | 0, 5, 7 | 3, 3, 1 |
| 7sus4 | 0, 5, 7, 10 | 3, 3, 1, 2.5 |
| Add9 | 0, 4, 7, 14 | 3, 3, 1, 1.5 |
| 7b9 | 0, 4, 7, 10, 13 | 3, 3, 1, 3, 1.5 |
| 7#9 | 0, 4, 7, 10, 15 | 3, 3, 1, 3, 1.5 |
| 7#11 | 0, 4, 7, 10, 18 | 3, 3, 1, 3, 1.2 |
| 7#5 / 7b5 | 0,4,8,10 / 0,4,6,10 | 3, 3, 1.5, 3 |

*(Table extensible — nouveaux templates ajoutables sans toucher au code, si on la sort dans un fichier de config JSON — voir §5.)*

## 4. Algorithme de scoring

Pour un ensemble de classes de hauteurs actives `H` (0–11) et chaque couple (fondamentale candidate `r` ∈ 0–11, template `T`) :

```
score(r, T) =  Σ poids(i)  pour chaque intervalle i de T présent dans H (transposé par r)
             - pénalité_notes_manquantes(intervalles structurants absents)
             - pénalité_notes_étrangères(notes de H non expliquées par T)
             + bonus_continuité(si même accord que précédemment détecté)
```

- **Pénalité notes manquantes** : plus faible si c'est la quinte (souvent omise en jazz), plus forte si c'est la fondamentale ou la 3ce/7e (notes de guide).
- **Pénalité notes étrangères** : une note active non couverte par le template est probablement soit une extension légitime (auquel cas un template plus riche gagnera naturellement plus de points), soit une note de passage — le poids de cette pénalité est un paramètre réglable.
- **Bonus de continuité** : évite le "flickering" (changement d'accord à chaque appui de note transitoire) en favorisant légèrement l'accord précédent tant qu'il reste plausible.

Le couple `(r, T)` de score maximal est retenu. Le **bass** (note la plus grave réellement jouée) est comparé à la fondamentale trouvée : s'il diffère, l'accord est signalé comme "slash" (ex. `Dm7/G`), utile pour les walking bass qui suivent l'accord sans se soucier de l'inversion jouée au clavier.

## 5. Format de configuration des templates

Séparé du code pour rester ajustable sans recompilation :

```json
{
  "templates": [
    { "quality": "maj7", "intervals": [0,4,7,11], "weights": [3,3,1,3] },
    { "quality": "m7b5", "intervals": [0,3,6,10], "weights": [3,3,2,3] }
  ],
  "scoring": {
    "missing_root_penalty": 4.0,
    "missing_guide_tone_penalty": 3.0,
    "missing_fifth_penalty": 0.5,
    "foreign_note_penalty": 1.5,
    "continuity_bonus": 1.2
  }
}
```

## 6. Gestion temporelle (`NoteHoldTracker`)

- **Fenêtre de stabilisation** : ~30–50 ms après un changement de notes actives avant de considérer un nouvel accord comme "confirmé" (évite de réagir à un arpège ou un doigté imprécis).
- **Hystérésis** : un nouvel accord ne remplace l'accord courant que si son score dépasse celui de l'accord courant réévalué avec les nouvelles notes, d'une marge minimale (paramètre réglable).
- **Sortie** : un événement `ChordChanged { root, quality, bass, timestamp }` émis uniquement lors d'un changement confirmé — c'est cet événement que consomme le `PatternSequencer`.

## 7. Stratégie de test

- **`ChordAnalyzer`** : tests table-driven purement unitaires, aucun mock nécessaire.
  Exemples de cas à couvrir :
  - Triade complète simple (`{C,E,G}` → C maj)
  - Shell voicing jazz (`{E,Bb}` seul, sans fondamentale ni quinte → doit reconnaître `C7` si la basse ou le contexte le suggère — cas limite à documenter : sans fondamentale ni contexte, plusieurs interprétations valides, ex. `E dim` partiel ; on testera que le score classe correctement les candidats plausibles)
  - Voicing rootless piano typique (`{E,G,Bb,D}` → `Cmaj9` ou `C6/9` selon poids)
  - Accord avec note de passage (chromatisme) → vérifier que la note étrangère ne fait pas basculer vers un mauvais accord
  - Slash chord (`{D,F,A,C}` avec basse G → `G7sus4` ou `Dm/G` selon convention choisie — à trancher ensemble)
- **`NoteHoldTracker`** : tests avec flux d'événements simulés `(timestamp, note, velocity, on/off)`, vérification que :
  - un arpège rapide ne génère qu'un seul `ChordChanged`
  - une note de passage tenue moins que la fenêtre de stabilisation n'est pas prise en compte
  - l'hystérésis empêche un changement d'accord "limite" de osciller

Outil CLI de test : `chord_detector_replay <fichier_events.json>` (déjà mentionné dans la spec de styles) — rejoue un fichier d'événements et affiche la séquence d'accords détectés, comparable à une séquence attendue.

---

## 8. Décisions de conception validées

1. **Convention slash chord** : `{D,F,A,C}` avec basse `G` est résolu en **`Dm7/G`** (et non `G7sus4`). Le champ de sortie est toujours `{root, quality, bass}`, avec `bass == root` dans le cas standard.

   **Correction apportée pendant l'implémentation (validée par les tests) :** la conception initiale prévoyait d'exclure la basse de l'analyse harmonique. En pratique, cela casse le cas le plus fréquent — celui où la basse joue justement la fondamentale de l'accord (ex. `{C,E,G}` avec basse `C` : exclure `C` empêche `ChordAnalyzer` de reconnaître son propre accord de référence). La bonne approche, confirmée par `test_chord_analyzer.cpp`, est de **laisser la basse participer pleinement au matching comme n'importe quelle autre note** ; la convention `Dm7/G` émerge alors naturellement de la pondération des templates (le template `min7` explique mieux l'ensemble complet que `7sus4`), sans traitement spécial de la basse.

2. **Pédalier exclu de la détection d'accord** : seul le canal MIDI "Lower" (clavier inférieur) alimente le `ChordAnalyzer`/`NoteHoldTracker`. Le pédalier reste un flux MIDI totalement séparé, non consommé par ce module (il pourra éventuellement piloter directement la voix basse de l'arrangeur dans une itération future, mais ce n'est pas dans le périmètre du détecteur d'accords).

3. **Mode "accord figé" activable/désactivable** : ajout d'un paramètre d'état dans `NoteHoldTracker`, `sustain_mode : bool`, contrôlable en direct via message OSC (`/arrangeur/chord_sustain <0|1>`) depuis le dashboard PySide6.
   - `sustain_mode = false` (par défaut classique) : quand toutes les notes de l'accord sont relâchées, le `ChordAnalyzer` n'a plus de notes actives → l'accord courant est explicitement effacé (état "pas d'accord", généralement traité en aval comme "conserver le dernier accord pour la basse/batterie mais suspendre piano/guitare/cordes", à définir avec le `PatternSequencer`).
   - `sustain_mode = true` : quand toutes les notes sont relâchées, le dernier accord détecté **reste actif** jusqu'à ce qu'un nouvel ensemble de notes produise un accord dont le score dépasse celui de l'accord figé avec une marge suffisante (même mécanisme d'hystérésis que pour un changement normal). Cela permet de jouer par touches successives sans garder la main plaquée, comme c'est courant en jazz.
   - Ce booléen est un **paramètre d'exécution**, pas un choix de style : il vit dans l'état du `NoteHoldTracker`, indépendamment du style de rythme actif.
