# Genere un corpus exhaustif : les 21 qualites d'accord x les 12 fondamentales
# (252 cas), a partir des memes intervalles que ChordTemplateLibrary::built_in_default()
# (chord_template.cpp) et de la meme table de noms que Chord::to_string() (chord.cpp)
# -- garantit que les noms attendus correspondent exactement a la convention reelle.

NOTE_NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]

# (quality_display_suffix, intervals) -- copie exacte de kQualityTable / built_in_default()
QUALITIES = [
    ("",       [0, 4, 7]),           # Maj
    ("maj7",   [0, 4, 7, 11]),       # Maj7
    ("6",      [0, 4, 7, 9]),        # Six
    ("7",      [0, 4, 7, 10]),       # Dom7
    ("9",      [0, 4, 7, 10, 14]),   # Dom9
    ("13",     [0, 4, 7, 10, 14, 21]), # Dom13
    ("m",      [0, 3, 7]),           # Min
    ("m7",     [0, 3, 7, 10]),       # Min7
    ("m6",     [0, 3, 7, 9]),        # Min6
    ("m/maj7", [0, 3, 7, 11]),       # MinMaj7
    ("dim",    [0, 3, 6]),           # Diminished (triade, sans 7e)
    ("m7b5",   [0, 3, 6, 10]),       # HalfDiminished
    ("dim7",   [0, 3, 6, 9]),        # Diminished7
    ("aug",    [0, 4, 8]),           # Augmented
    ("sus4",   [0, 5, 7]),           # Sus4
    ("7sus4",  [0, 5, 7, 10]),       # Dom7Sus4
    ("add9",   [0, 4, 7, 14]),       # Add9
    ("7b9",    [0, 4, 7, 10, 13]),   # Dom7Flat9
    ("7#9",    [0, 4, 7, 10, 15]),   # Dom7Sharp9
    ("7#11",   [0, 4, 7, 10, 18]),   # Dom7Sharp11
    ("7#5",    [0, 4, 8, 10]),       # Dom7Sharp5
    ("7b5",    [0, 4, 6, 10]),       # Dom7Flat5
    ("maj7b5", [0, 4, 6, 11]),       # Maj7Flat5
    ("maj7#5", [0, 4, 8, 11]),       # Maj7Sharp5
]

BASE_OCTAVE = 48  # C3 -- laisse assez de marge pour les intervalles etendus (jusqu'a +21)

lines = []
lines.append("# Corpus exhaustif : 24 qualites d'accord x 12 fondamentales = 288 cas")
lines.append("# Genere automatiquement depuis chord_template.cpp / chord.cpp -- voir generate_corpus.py")
lines.append("# Position fondamentale (pas d'inversion) : la fondamentale est toujours la note la plus grave.")
lines.append("")

for root in range(12):
    lines.append(f"# --- {NOTE_NAMES[root]} ---")
    for suffix, intervals in QUALITIES:
        expected = f"{NOTE_NAMES[root]}{suffix}"
        notes = [BASE_OCTAVE + root + iv for iv in intervals]
        lines.append(f"{expected:<10} " + " ".join(str(n) for n in notes))
    lines.append("")

with open("corpus_jazz_complet.txt", "w") as f:
    f.write("\n".join(lines) + "\n")

print(f"{12*len(QUALITIES)} cas generes dans corpus_jazz_complet.txt")
