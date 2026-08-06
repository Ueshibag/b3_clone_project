#!/usr/bin/env bash
# À exécuter sur RPi5 #1 : connecte les ports MIDI Arduino Due vers
# setBfree et vers l'arrangeur via pw-link.
set -euo pipefail
# TODO: noms de ports réels une fois le matériel connecté
# pw-link "Arduino Due:Upper"  "setBfree:midi_in"
# pw-link "Arduino Due:Lower"  "arranger_engine:chord_in"
echo "TODO: compléter avec les noms de ports réels (pw-link -o / pw-link -i pour lister)"
