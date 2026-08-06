#include "voicing_engine/voicing_engine.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <stdexcept>

namespace arranger::voicing_engine {

namespace {

using chord_detector::ChordTemplate;
using chord_detector::ChordTemplateLibrary;

const ChordTemplateLibrary& default_template_library() {
    static const ChordTemplateLibrary lib = ChordTemplateLibrary::built_in_default();
    return lib;
}

const ChordTemplate& template_for_quality(const ChordTemplateLibrary& lib, ChordQuality quality) {
    for (const auto& tpl : lib.templates()) {
        if (tpl.quality == quality) return tpl;
    }
    throw std::invalid_argument("voicing_engine: aucun template pour cette qualité d'accord");
}

// Classe un intervalle brut (valeur littérale, voir chord_analyzer.cpp pour
// la même convention) selon le rôle harmonique à 9 valeurs de style_library.
// Note : l'intervalle 9 (sixte, propre aux accords "six"/"min6") est regroupé
// avec le rôle Seventh -- demander la "septième" d'un accord "six" renvoie
// donc la sixte, ce qui est le comportement musicalement attendu (c'est la
// note de couleur la plus haute du triad+6).
bool interval_matches_role(int interval, HarmonicRole role) {
    switch (role) {
        case HarmonicRole::Root:
            return interval == 0;
        case HarmonicRole::Third:
            return interval == 3 || interval == 4;
        case HarmonicRole::Fifth:
            return interval == 6 || interval == 7 || interval == 8;
        case HarmonicRole::Seventh:
            return interval == 9 || interval == 10 || interval == 11;
        case HarmonicRole::Ninth:
            return interval == 13 || interval == 14 || interval == 15;
        case HarmonicRole::Eleventh:
            return interval == 17 || interval == 18;
        case HarmonicRole::Thirteenth:
            return interval == 20 || interval == 21;
        case HarmonicRole::ChromaticApproach:
        case HarmonicRole::ChordToneNearest:
            return false;  // jamais résolus par une correspondance directe de template
    }
    return false;
}

// Cherche dans le template de la qualité donnée un intervalle correspondant
// au rôle demandé. std::nullopt si absent (ex. pas de tierce sur un sus4).
std::optional<int> raw_interval_for_role(const ChordTemplate& tpl, HarmonicRole role) {
    for (std::uint8_t interval : tpl.intervals) {
        if (interval_matches_role(interval, role)) return static_cast<int>(interval);
    }
    return std::nullopt;
}

// Repli quand le rôle est absent du template : conventions documentées,
// ajustables si l'oreille en décide autrement.
std::optional<int> fallback_interval_for_role(ChordQuality quality, HarmonicRole role) {
    if (role == HarmonicRole::Third &&
        (quality == ChordQuality::Sus4 || quality == ChordQuality::Dom7Sus4)) {
        return 5;  // la quarte suspendue remplace la tierce absente
    }
    if (role == HarmonicRole::Ninth) return 14;    // neuvième naturelle, couleur quasi universelle
    if (role == HarmonicRole::Eleventh) return 17;  // onzième naturelle
    if (role == HarmonicRole::Thirteenth) return 21;  // treizième naturelle
    if (role == HarmonicRole::Seventh) {
        // Convention : familles "majeures" reçoivent une septième majeure en
        // note de couleur, toutes les autres une septième mineure -- voir
        // docs/specs/ pour la justification, ajustable par oreille.
        const bool major_family =
            quality == ChordQuality::Maj || quality == ChordQuality::Six || quality == ChordQuality::Augmented;
        return major_family ? 11 : 10;
    }
    return std::nullopt;
}

// Trouve, parmi les intervalles du template, la note MIDI réelle la plus
// proche de `original_note` (recherche register-agnostic, utilisée pour
// HarmonicRole::ChordToneNearest).
std::uint8_t nearest_chord_tone_note(const ChordTemplate& tpl, std::uint8_t root_pitch_class,
                                      std::uint8_t original_note) {
    int best_note = original_note;
    int best_distance = std::numeric_limits<int>::max();

    for (std::uint8_t interval : tpl.intervals) {
        const int pitch_class = ((root_pitch_class + interval) % 12 + 12) % 12;
        const int diff = static_cast<int>(original_note) - pitch_class;
        const int octave_multiple = static_cast<int>(std::lround(diff / 12.0));
        const int candidate = pitch_class + 12 * octave_multiple;
        const int distance = std::abs(candidate - static_cast<int>(original_note));
        if (distance < best_distance) {
            best_distance = distance;
            best_note = candidate;
        }
    }
    return static_cast<std::uint8_t>(std::clamp(best_note, 0, 127));
}

// Table statique des rôles composant chaque voicing nommé, dans l'ordre où
// ils doivent être empilés en position ascendante (voir explication du
// mécanisme drop2 dans docs/specs/ -- l'ordre des rôles encode directement
// la forme finale, pas besoin de réarrangement après coup).
const std::map<std::string, std::vector<HarmonicRole>>& voicing_style_table() {
    using R = HarmonicRole;
    static const std::map<std::string, std::vector<HarmonicRole>> table = {
        {"shell_3_7", {R::Third, R::Seventh}},
        {"rootless_A", {R::Third, R::Fifth, R::Seventh, R::Ninth}},
        {"rootless_B", {R::Seventh, R::Ninth, R::Third, R::Fifth}},
        {"drop2", {R::Fifth, R::Root, R::Third, R::Seventh}},
        {"triad_close", {R::Root, R::Third, R::Fifth}},
    };
    return table;
}

}  // namespace

std::uint8_t pitch_class_from_note_name(const std::string& note_name) {
    if (note_name.empty()) throw std::invalid_argument("pitch_class_from_note_name: chaîne vide");

    static const std::map<char, int> kBase = {{'C', 0}, {'D', 2}, {'E', 4}, {'F', 5},
                                               {'G', 7}, {'A', 9}, {'B', 11}};
    auto base_it = kBase.find(static_cast<char>(std::toupper(note_name[0])));
    if (base_it == kBase.end()) {
        throw std::invalid_argument("pitch_class_from_note_name: lettre de note invalide dans \"" +
                                     note_name + "\"");
    }
    int pc = base_it->second;
    if (note_name.size() > 1) {
        if (note_name[1] == '#') {
            pc += 1;
        } else if (note_name[1] == 'b') {
            pc -= 1;
        }
        // tout autre caractère (ex. "m", "7", "maj"...) fait partie de la
        // qualité de l'accord, pas de la fondamentale -- ignoré ici.
    }
    return static_cast<std::uint8_t>(((pc % 12) + 12) % 12);
}

std::uint8_t transpose_chord_relative_note(std::uint8_t original_note, HarmonicRole role,
                                            std::uint8_t reference_root_pitch_class,
                                            const Chord& target_chord) {
    const auto& lib = default_template_library();
    const ChordTemplate& target_tpl = template_for_quality(lib, target_chord.quality);

    if (role == HarmonicRole::ChordToneNearest) {
        return nearest_chord_tone_note(target_tpl, target_chord.root, original_note);
    }
    if (role == HarmonicRole::ChromaticApproach) {
        throw std::invalid_argument(
            "transpose_chord_relative_note: HarmonicRole::ChromaticApproach nécessite l'accord "
            "suivant, non disponible ici -- à traiter dans pattern_sequencer");
    }

    // Registre d'octave de la note telle qu'écrite : on retrouve la
    // fondamentale de référence transposée dans la même octave que la note
    // écrite, ce qui permet de replacer la même fondamentale (déplacée vers
    // la nouvelle tonalité) au même registre.
    const int written_interval =
        ((static_cast<int>(original_note) - reference_root_pitch_class) % 12 + 12) % 12;
    const int reference_root_in_register = static_cast<int>(original_note) - written_interval;
    const int target_root_in_register =
        reference_root_in_register + (static_cast<int>(target_chord.root) - reference_root_pitch_class);

    int interval = 0;
    if (auto found = raw_interval_for_role(target_tpl, role)) {
        interval = *found;
    } else if (auto fallback = fallback_interval_for_role(target_chord.quality, role)) {
        interval = *fallback;
    } else {
        throw std::invalid_argument("transpose_chord_relative_note: rôle non réalisable pour cette qualité");
    }

    return static_cast<std::uint8_t>(std::clamp(target_root_in_register + interval, 0, 127));
}

VoicingEngine::VoicingEngine() : template_library_(ChordTemplateLibrary::built_in_default()) {}

int VoicingEngine::interval_for_role(ChordQuality quality, HarmonicRole role) const {
    if (role == HarmonicRole::ChromaticApproach) {
        throw std::invalid_argument(
            "VoicingEngine::interval_for_role: ChromaticApproach n'est jamais réalisable ici (voir "
            "transpose_chord_relative_note / pattern_sequencer)");
    }
    if (role == HarmonicRole::ChordToneNearest) {
        throw std::invalid_argument(
            "VoicingEngine::interval_for_role: ChordToneNearest nécessite la note d'origine, "
            "utiliser transpose_chord_relative_note");
    }

    const ChordTemplate& tpl = template_for_quality(template_library_, quality);
    if (auto found = raw_interval_for_role(tpl, role)) return *found;
    if (auto fallback = fallback_interval_for_role(quality, role)) return *fallback;
    throw std::invalid_argument("VoicingEngine::interval_for_role: rôle non réalisable pour cette qualité");
}

std::vector<std::uint8_t> VoicingEngine::compute_voicing(
    const std::string& voicing_style, const Chord& chord,
    const std::vector<std::uint8_t>& previous_voicing) const {
    const auto& table = voicing_style_table();
    auto it = table.find(voicing_style);
    if (it == table.end()) {
        throw std::invalid_argument("VoicingEngine::compute_voicing: style de voicing inconnu: " +
                                     voicing_style);
    }
    const std::vector<HarmonicRole>& roles = it->second;

    std::vector<int> pitch_classes;
    pitch_classes.reserve(roles.size());
    for (HarmonicRole role : roles) {
        const int interval = interval_for_role(chord.quality, role);
        const int pc = ((static_cast<int>(chord.root) + interval) % 12 + 12) % 12;
        pitch_classes.push_back(pc);
    }

    std::vector<std::uint8_t> result(roles.size());

    if (previous_voicing.size() == roles.size()) {
        // Conduite des voix : chaque note se déplace le moins possible par
        // rapport à la note précédente occupant la même position.
        for (std::size_t i = 0; i < roles.size(); ++i) {
            const int pc = pitch_classes[i];
            const int prev = previous_voicing[i];
            const int octave_multiple = static_cast<int>(std::lround((prev - pc) / 12.0));
            const int candidate = pc + 12 * octave_multiple;
            result[i] = static_cast<std::uint8_t>(std::clamp(candidate, 0, 127));
        }
    } else {
        // Pas de voicing précédent comparable : position ascendante resserrée,
        // centrée autour du do central (60).
        constexpr int kCentralRegister = 60;
        int previous_note = -1;
        for (std::size_t i = 0; i < roles.size(); ++i) {
            const int pc = pitch_classes[i];
            int candidate;
            if (previous_note < 0) {
                const int octave_multiple = static_cast<int>(std::lround((kCentralRegister - pc) / 12.0));
                candidate = pc + 12 * octave_multiple;
            } else {
                candidate = pc;
                while (candidate <= previous_note) candidate += 12;
            }
            result[i] = static_cast<std::uint8_t>(std::clamp(candidate, 0, 127));
            previous_note = candidate;
        }
    }

    return result;
}

}  // namespace arranger::voicing_engine
