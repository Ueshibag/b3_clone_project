#pragma once
#include <string>

#include "style_library/style.hpp"

namespace arranger::style_library {

// Charge un style complet depuis un dossier respectant l'arborescence décrite
// dans docs/specs/spec_bibliotheque_styles.md :
//
//   <dir>/style.json
//   <dir>/patterns/<pattern_id>.mid
//   <dir>/patterns/<pattern_id>.roles.json
//
// Toutes les erreurs (fichier manquant, JSON invalide, référence à un
// pattern absent, tailles intervals/weights incohérentes...) sont signalées
// par une exception std::runtime_error avec un message explicite incluant le
// chemin concerné -- volontairement fail-fast : mieux vaut un plantage clair
// au chargement qu'un style silencieusement incomplet en concert.
class StyleLoader {
public:
    static Style load_from_directory(const std::string& dir_path);
};

}  // namespace arranger::style_library
