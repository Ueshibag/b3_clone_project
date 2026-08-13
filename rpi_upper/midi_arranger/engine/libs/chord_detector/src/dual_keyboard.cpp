#include "chord_detector/dual_keyboard.hpp"

namespace arranger::chord_detector {

namespace {
bool is_confident_chord(const std::optional<Chord>& chord, bool held) {
    return held && chord.has_value() && chord->confidence >= kMinChordConfidence;
}
}  // namespace

CombinedChordState reconcile_chord(const std::optional<Chord>& lower_chord, bool lower_held,
                                    std::chrono::steady_clock::time_point lower_confirmed_at,
                                    const std::optional<Chord>& upper_chord, bool upper_held,
                                    std::chrono::steady_clock::time_point upper_confirmed_at) {
    const bool lower_ok = is_confident_chord(lower_chord, lower_held);
    const bool upper_ok = is_confident_chord(upper_chord, upper_held);

    if (lower_ok && upper_ok) {
        // Départage par fraîcheur, pas par confidence brute : deux triades
        // simples ont quasi toujours confidence == 1.0 (voir commentaire dans
        // le .hpp), donc comparer les confidences reviendrait presque
        // toujours à retomber sur l'égalité ci-dessous.
        if (lower_confirmed_at > upper_confirmed_at) return {lower_chord, true};
        return {upper_chord, true};  // upper départage une égalité stricte
    }
    if (upper_ok) return {upper_chord, true};
    if (lower_ok) return {lower_chord, true};

    // Aucun accord confiant tenu : renvoie le plus récemment confirmé des
    // deux (n'importe lequel s'il n'y en a qu'un), marqué non tenu.
    if (upper_chord.has_value() && lower_chord.has_value()) {
        return (lower_confirmed_at > upper_confirmed_at) ? CombinedChordState{lower_chord, false}
                                                           : CombinedChordState{upper_chord, false};
    }
    if (upper_chord.has_value()) return {upper_chord, false};
    if (lower_chord.has_value()) return {lower_chord, false};
    return {std::nullopt, false};
}

}  // namespace arranger::chord_detector
