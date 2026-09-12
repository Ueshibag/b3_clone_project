#pragma once
// style_overrides.hpp
//
// Correction manuelle, par style, de l'instrument (program/bankMsb/bankLsb)
// reellement joue sur un canal donne -- voir decision utilisateur : le
// Program Change embarque dans un .STY peut diverger de son etiquette CASM
// (texte descriptif, jamais utilise pour selectionner le son sur du vrai
// materiel Yamaha) -- cas reel trouve a l'ecoute sur Chicago12bar/introB :
// canal 14 etiquete "Electric Clean Guitar" dans le CASM, mais program=50
// (= "Synth Strings 1" en GM standard) embarque de facon coherente sur
// TOUTES les sections qui utilisent ce canal (pas un artefact d'extraction
// -- verifie). Notre moteur suit a raison la valeur MIDI reelle (c'est ce
// qu'un vrai clavier Yamaha ferait aussi), mais rien ne garantit que cette
// valeur embarquee soit elle-meme correcte/voulue -- ce mecanisme permet
// de la corriger manuellement, style par style, une fois le probleme
// identifie a l'ecoute.
//
// Format attendu dans style_meta.json (optionnel, cle "instrument_overrides"
// -- meme fichier que celui deja utilise pour surcharger name/family, voir
// scripts/generate_styles_catalog.py) :
//
//   {
//     "name": "...", "family": "...",
//     "instrument_overrides": {
//       "14": {"program": 27, "bankMsb": 0, "bankLsb": 0}
//     }
//   }
//
// Chaque cle est un numero de canal MIDI (1-16, meme convention que
// cadenza::arranger::Part::midiChannel) en CHAINE (contrainte du format
// JSON, les cles d'objet sont toujours des chaines). Chaque champ
// (program/bankMsb/bankLsb) est optionnel independamment des deux autres --
// seuls les champs presents sont modifies, le reste garde sa valeur telle
// qu'extraite du .STY par StyParser. Un canal absent de cette table n'est
// jamais touche.

#include <filesystem>
#include <string>

#include "Arranger/Style.h"

namespace arranger::style_overrides {

// Lit style_meta_path (typiquement <dossier_du_style>/style_meta.json) et
// applique les surcharges "instrument_overrides" qu'il contient aux parts
// de `style`, en place, sur TOUTES les sections (une surcharge de canal
// s'applique partout ou ce canal apparait, pas section par section --
// coherent avec le cas reel trouve, ou l'incoherence etait presente sur
// toutes les sections utilisant ce canal).
//
// Robuste par conception (fichier edite a la main, doit tolerer les
// erreurs sans jamais faire planter le moteur) :
//   - fichier absent : aucun effet, silencieux (pas d'erreur -- la plupart
//     des styles n'ont pas de style_meta.json du tout, c'est la norme)
//   - JSON malforme : aucune surcharge appliquee, message d'avertissement
//     sur std::cerr (pas d'exception)
//   - cle "instrument_overrides" absente : aucun effet, silencieux
//   - numero de canal invalide (hors 1-16) ou non numerique : cette entree
//     est ignoree (avertissement), les autres entrees valides restent
//     appliquees
//   - champ program/bankMsb/bankLsb hors 0-127 : ignore (avertissement),
//     les autres champs de la meme entree restent appliques
//
// Retourne le nombre de canaux effectivement modifies (0 si rien a
// appliquer, y compris en cas d'absence de fichier) -- utile pour les
// tests et pour un message de log clair a l'appelant.
int apply_instrument_overrides(cadenza::arranger::Style& style,
                                const std::filesystem::path& style_meta_path);

}  // namespace arranger::style_overrides
