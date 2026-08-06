#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "chord_detector/chord.hpp"

namespace arranger::chord_detector {

struct ChordTemplate {
    ChordQuality quality;
    std::vector<std::uint8_t> intervals;  // demi-tons depuis la fondamentale
    std::vector<double> weights;          // poids par intervalle, même ordre
};

struct ScoringParams {
    double missing_root_penalty = 4.0;
    double missing_guide_tone_penalty = 3.0;
    double missing_fifth_penalty = 0.5;
    double foreign_note_penalty = 1.5;
    double continuity_bonus = 1.2;
};

class ChordTemplateLibrary {
public:
    // Charge la config depuis un fichier JSON (voir config/chord_templates.json).
    // Utilisé par l'application réelle : permet d'ajuster les templates/pondérations
    // sans recompiler.
    static ChordTemplateLibrary load_from_file(const std::string& path);

    // Bibliothèque équivalente codée en dur (mêmes valeurs que
    // config/chord_templates.json). Utilisée par les tests unitaires pour
    // rester totalement indépendants du système de fichiers.
    static ChordTemplateLibrary built_in_default();

    [[nodiscard]] const std::vector<ChordTemplate>& templates() const { return templates_; }
    [[nodiscard]] const ScoringParams& scoring_params() const { return scoring_; }

private:
    std::vector<ChordTemplate> templates_;
    ScoringParams scoring_;
};

}  // namespace arranger::chord_detector
