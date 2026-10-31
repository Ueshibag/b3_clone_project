#!/usr/bin/env python3
"""
Post-traitement PrusaSlicer pour plaque bicolore (texte blanc coplanaire + plaque noire)
sur imprimante a extrudeur unique (MK4/MK4S), avec M600 dans le G-code de changement d'outil.

Ce que fait le script (uniquement sur le premier M600 du fichier) :
  1. Apres le M600, le retour en Z est de 4 mm au lieu de 5 mm : la buse reste a 1,2 mm
     au-dessus de la plaque au lieu de redescendre sur les lettres blanches.
  2. Supprime la commande "T<n>" qui suit le M600 (un seul extrudeur physique).
  3. Insere un bloc de remise en etat de l'extrudeur (moteurs, mode relatif, temperature,
     ligne de purge suivie d'un essuyage de la buse), sans lequel le filament noir n'est pas entraine apres la pause.
  4. Sur la premiere couche, apres le M600, entoure chaque deplacement a vide d'une levee
     de la buse a 1,2 mm, pour ne pas arracher les lettres blanches deja imprimees.

Usage (PrusaSlicer l'appelle tout seul) :  python3 postprocess_bicolore.py fichier.gcode
Le fichier est modifie sur place. Sans M600, ou fichier deja traite : rien n'est change.
Ne fonctionne que sur du G-code texte (decocher "Supports binary G-code").
"""
import re
import sys

HOP_Z = 1.2          # hauteur de levee pendant les deplacements (mm)
HOP_FEED = 1200      # vitesse des mouvements en Z (mm/min)
PRIME_MM = 4         # filament extrude pendant la ligne de purge (mm)
PRIME_FEED = 400     # vitesse de la ligne de purge (mm/min)
PURGE_Y_END = 70     # la purge va de Y20 (point de pause) a Y70, a X20, hors de la plaque
MARKER = "; --- bicolore postprocess applied ---"

RE_TRAVEL = re.compile(r"^G1\s")
RE_Z = re.compile(r"\sZ-?[\d.]+")


def is_travel(line):
    """Deplacement a vide : G1 avec X ou Y, sans E."""
    if not RE_TRAVEL.match(line):
        return False
    body = line.split(";", 1)[0]
    words = body.split()[1:]
    letters = {w[0] for w in words if w}
    return ("X" in letters or "Y" in letters) and "E" not in letters


def find_temperature(lines, i_m600):
    """Temperature de la premiere couche, lue dans la config en fin de fichier."""
    for l in reversed(lines):
        if l.startswith("; first_layer_temperature ="):
            m = re.search(r"=\s*(\d+)", l)
            if m:
                return int(m.group(1))
    for l in lines[i_m600:i_m600 + 60]:
        m = re.match(r"M10[49]\s+S(\d+)", l)
        if m:
            return int(m.group(1))
    return 220


def main(path):
    with open(path, encoding="utf-8", errors="surrogateescape", newline="") as f:
        text = f.read()
    if text.startswith("bgcode") or "GCDE" in text[:4]:
        sys.exit("Fichier G-code binaire : decochez 'Supports binary G-code' dans les reglages imprimante.")
    nl = "\r\n" if "\r\n" in text[:5000] else "\n"
    lines = text.split(nl)

    if any(l.strip() == MARKER for l in lines[:200]):
        print("Deja traite, rien a faire.")
        return
    try:
        i_m600 = next(i for i, l in enumerate(lines) if l.strip() == "M600")
    except StopIteration:
        print("Pas de M600 : rien a faire.")
        return

    # Z de la couche en cours (derniere ligne ';Z:' avant le M600)
    layer_z = 0.2
    for l in reversed(lines[:i_m600]):
        if l.startswith(";Z:"):
            layer_z = float(l[3:])
            break

    temp = find_temperature(lines, i_m600)

    # fin de la premiere couche : prochain ;LAYER_CHANGE apres le M600
    i_end = next((i for i in range(i_m600, len(lines)) if lines[i].startswith(";LAYER_CHANGE")), len(lines))

    out = lines[:i_m600 + 1]
    i = i_m600 + 1

    # --- etape 1 a 3 : retour Z, suppression de T<n>, remise en etat de l'extrudeur
    done_z = done_t = False
    while i < i_end and not done_t:
        l = lines[i]
        if not done_z and l.startswith("G1 Z-5"):
            out.append("G1 Z-4 F1000 ; reste leve de 1 mm apres la pause")
            done_z = True
        elif re.fullmatch(r"T\d+", l.strip()):
            out.append("; (supprime) " + l + " : un seul extrudeur physique")
            out += [
                "; --- remise en etat de l'extrudeur apres M600 ---",
                "M17 ; moteurs actifs",
                "M302 S160 ; extrusion autorisee a partir de 160C",
                "M83 ; extrusion relative",
                "M109 S%d ; attendre la temperature" % temp,
                "G92 E0",
                "; ligne de purge sur le plateau, hors de la plaque, puis essuyage de la buse",
                "G1 Z0.3 F1000",
                "G1 Y%g E%g F%d ; purge" % (PURGE_Y_END, PRIME_MM, PRIME_FEED),
                "G1 Y%g Z0.8 F1500 ; essuyage : le filament restant reste sur la ligne" % (PURGE_Y_END + 6),
                "G1 Z1.2 F1000",
                "G92 E0",
            ]
            done_t = True
        else:
            out.append(l)
        i += 1
    if not done_t:
        sys.exit("Aucun 'T<n>' apres le M600 : le fichier ne ressemble pas a l'export attendu, rien modifie.")

    # --- etape 4 : levees sur la couche 1, apres la pause
    hops = 0
    while i < i_end:
        l = lines[i]
        if is_travel(l):
            j = i
            group = []
            while j < i_end and is_travel(lines[j]):
                group.append(RE_Z.sub("", lines[j]))
                j += 1
            out.append("G1 Z%.2f F%d ; levee au-dessus du texte blanc" % (HOP_Z, HOP_FEED))
            out += group
            out.append("G1 Z%.3f F%d" % (layer_z, HOP_FEED))
            hops += 1
            i = j
        else:
            out.append(l)
            i += 1

    out += lines[i_end:]
    out.insert(0, MARKER)
    with open(path, "w", encoding="utf-8", errors="surrogateescape", newline="") as f:
        f.write(nl.join(out))
    print("Bicolore : %d levees ajoutees, temperature %d C, couche Z=%.2f" % (hops, temp, layer_z))


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit("Usage : postprocess_bicolore.py fichier.gcode")
    main(sys.argv[1])
