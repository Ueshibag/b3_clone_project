#include "chord_detector/chord_analyzer.hpp"

#include <algorithm>

namespace arranger::chord_detector {

namespace {

// Rôle harmonique d'un intervalle, déterminé à partir de sa valeur *littérale*
// (pas réduite modulo 12) pour distinguer par exemple le 6 structurant d'un
// accord "six" (intervalle 9) de la 13e optionnelle d'un "dom13" (intervalle 21).
enum class IntervalRole { Root, Third, Fifth, SixthOrSeventh, Extension };

IntervalRole classify_interval(std::uint8_t interval) {
    switch (interval) {
        case 0:
            return IntervalRole::Root;
        case 3:
        case 4:
            return IntervalRole::Third;
        case 6:
        case 7:
        case 8:
            return IntervalRole::Fifth;
        case 9:   // sixte (accords "six"/"min6")
        case 10:  // septième mineure
        case 11:  // septième majeure
            return IntervalRole::SixthOrSeventh;
        default:  // 9e, 11e, 13e et leurs altérations : couleurs optionnelles
            return IntervalRole::Extension;
    }
}

double missing_penalty(IntervalRole role, const ScoringParams& params) {
    switch (role) {
        case IntervalRole::Root:
            return params.missing_root_penalty;
        case IntervalRole::Third:
        case IntervalRole::SixthOrSeventh:
            return params.missing_guide_tone_penalty;
        case IntervalRole::Fifth:
            return params.missing_fifth_penalty;
        case IntervalRole::Extension:
            return 0.0;  // notes de couleur : absence non pénalisée
    }
    return 0.0;
}

struct Candidate {
    std::uint8_t root;
    const ChordTemplate* tpl;
    double score;
    // Score normalisé par la taille (poids max) du template -- c'est LUI qui
    // doit servir à comparer des candidats entre eux, pas `score` brut (voir
    // plus bas).
    double normalized_score;
};

}  // namespace

ChordAnalyzer::ChordAnalyzer(ChordTemplateLibrary library) : library_(std::move(library)) {}

std::optional<Chord> ChordAnalyzer::analyze(
    const std::set<std::uint8_t>& active_pitch_classes,
    std::uint8_t bass_pitch_class,
    const std::optional<Chord>& previous_chord) const {
    if (active_pitch_classes.empty()) return std::nullopt;

    // La basse participe pleinement au matching (elle est une note jouée
    // comme les autres) : l'exclure casserait le cas le plus courant, où la
    // basse joue justement la fondamentale de l'accord. La convention
    // "Dm7/G" plutôt que "G7sus4" (voir docs/specs/spec_detecteur_accords.md
    // §8.1) émerge naturellement de la pondération des templates -- pas d'un
    // traitement spécial de la basse.
    std::set<std::uint8_t> analysis_set = active_pitch_classes;
    analysis_set.insert(bass_pitch_class);

    const ScoringParams& params = library_.scoring_params();
    std::optional<Candidate> best;

    for (int root = 0; root < 12; ++root) {
        for (const ChordTemplate& tpl : library_.templates()) {
            double score = 0.0;

            for (std::size_t idx = 0; idx < tpl.intervals.size(); ++idx) {
                const std::uint8_t interval = tpl.intervals[idx];
                const std::uint8_t pitch_class =
                    static_cast<std::uint8_t>((root + interval) % 12);
                const bool present = analysis_set.count(pitch_class) > 0;

                if (present) {
                    score += tpl.weights[idx];
                } else {
                    score -= missing_penalty(classify_interval(interval), params);
                }
            }

            // Pénalité pour les notes actives que ce template n'explique pas.
            for (std::uint8_t pc : analysis_set) {
                const int rel = ((static_cast<int>(pc) - root) % 12 + 12) % 12;
                const bool explained = std::any_of(
                    tpl.intervals.begin(), tpl.intervals.end(),
                    [&](std::uint8_t iv) { return (iv % 12) == rel; });
                if (!explained) score -= params.foreign_note_penalty;
            }

            if (previous_chord.has_value() && previous_chord->root == root &&
                previous_chord->quality == tpl.quality) {
                score += params.continuity_bonus;
            }

            // Comparaison par score NORMALISÉ (score / poids max du template),
            // pas par score brut : un template plus riche (ex. "six", 4 notes)
            // peut accumuler plus de points bruts qu'un plus petit template
            // (ex. "min", 3 notes) qui, lui, matche PARFAITEMENT ses notes --
            // simplement parce qu'il a plus de poids total disponible à
            // gagner. Exemple concret qui a motivé ce correctif : {C,Eb,G}
            // matche "Cm" à 7/7 (confidence 1.0) mais aussi "D#6" à 7.5/9
            // (confidence 0.83, quinte manquante à peine pénalisée) -- 7.5 >
            // 7 en score brut ferait gagner D#6/C alors que Cm est la lecture
            // évidente. Normaliser d'abord rétablit la bonne comparaison
            // (1.0 > 0.83).
            double template_max = 0.0;
            for (double w : tpl.weights) template_max += w;
            const double normalized_score = template_max > 0.0 ? score / template_max : 0.0;

            bool better;
            if (!best.has_value()) {
                better = true;
            } else if (normalized_score != best->normalized_score) {
                better = normalized_score > best->normalized_score;
            } else if (tpl.intervals.size() != best->tpl->intervals.size()) {
                better = tpl.intervals.size() < best->tpl->intervals.size();
            } else {
                // Égalité parfaite de score ET de taille de template : cas
                // fréquent d'ambiguïté enharmonique réelle -- un accord
                // "six" et l'accord m7 de sa relative mineure (ex. D#6 et
                // Cm7 partagent EXACTEMENT les mêmes notes {C,D#,G,A#}),
                // de même pour les triades augmentées (symétriques, 3
                // lectures possibles) et les 7e diminuées (symétriques, 4
                // lectures). Rien dans le contenu harmonique ne permet de
                // trancher ; on privilégie par convention la lecture où la
                // basse jouée EST la fondamentale du candidat (pas besoin de
                // notation slash), plutôt que de désigner arbitrairement le
                // premier candidat rencontré dans l'ordre d'itération des
                // fondamentales (ce qui produisait des résultats comme
                // "Cm7/D#" au lieu de "D#6" en position fondamentale -- voir
                // chord_detector_replay et son corpus exhaustif, qui a
                // révélé systématiquement ce biais).
                const bool candidate_is_root_position = (root == bass_pitch_class);
                const bool current_best_is_root_position = (best->root == bass_pitch_class);
                better = candidate_is_root_position && !current_best_is_root_position;
            }

            if (better) {
                best = Candidate{static_cast<std::uint8_t>(root), &tpl, score, normalized_score};
            }
        }
    }

    if (!best.has_value()) return std::nullopt;

    const double confidence = std::clamp(best->normalized_score, 0.0, 1.0);

    return Chord{best->root, best->tpl->quality, bass_pitch_class, confidence};
}

}  // namespace arranger::chord_detector
