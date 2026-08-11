#include "chord_detector/dual_keyboard.hpp"

namespace arranger::chord_detector {

namespace {
bool is_confident_chord(const std::optional<Chord>& chord, bool held) {
    return held && chord.has_value() && chord->confidence >= kMinChordConfidence;
}
}  // namespace

CombinedChordState reconcile_chord(const std::optional<Chord>& lower_chord, bool lower_held,
                                    const std::optional<Chord>& upper_chord, bool upper_held) {
    const bool lower_ok = is_confident_chord(lower_chord, lower_held);
    const bool upper_ok = is_confident_chord(upper_chord, upper_held);

    if (lower_ok && upper_ok) {
        if (upper_chord->confidence >= lower_chord->confidence) return {upper_chord, true};
        return {lower_chord, true};
    }
    if (upper_ok) return {upper_chord, true};
    if (lower_ok) return {lower_chord, true};

    // Aucun accord confiant tenu : renvoie le dernier connu (n'importe
    // lequel des deux valeurs disponibles), marque non tenu.
    if (upper_chord.has_value()) return {upper_chord, false};
    if (lower_chord.has_value()) return {lower_chord, false};
    return {std::nullopt, false};
}

}  // namespace arranger::chord_detector
