#pragma once
#include <cstdint>
#include <optional>
#include <set>
#include "chord_detector/chord.hpp"
#include "chord_detector/chord_template.hpp"

namespace arranger::chord_detector {

// Fonction pure : aucune notion de temps ni d'état.
// Étant donné les classes de hauteur actives et la note de basse réelle,
// renvoie le meilleur accord candidat (ou nullopt si aucune note active).
class ChordAnalyzer {
public:
    explicit ChordAnalyzer(ChordTemplateLibrary library);

    [[nodiscard]] std::optional<Chord> analyze(
        const std::set<std::uint8_t>& active_pitch_classes,
        std::uint8_t bass_pitch_class,
        const std::optional<Chord>& previous_chord = std::nullopt) const;

private:
    ChordTemplateLibrary library_;
};

}  // namespace arranger::chord_detector
