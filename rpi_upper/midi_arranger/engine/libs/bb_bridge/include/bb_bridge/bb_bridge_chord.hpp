#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <vector>

#include "chord_detector/chord.hpp"
#include "chord_detector/chord_template.hpp"
#include "voicing_engine/voicing_engine.hpp"

namespace arranger::bb_bridge {

using chord_detector::Chord;
using style_library::HarmonicRole;

// Vrai si le gabarit BRUT de cette qualite contient reellement un intervalle
// de 7e (9, 10 ou 11 demi-tons -- meme critere que interval_matches_role
// dans voicing_engine.cpp, reimplemente ici car cette fonction est privee/
// anonyme dans ce fichier). Distinct de VoicingEngine::interval_for_role,
// qui INVENTE toujours une 7e "de convention" via son mecanisme de repli
// (utile pour un voicing musical color, pas pour representer fidelement
// "exactement ce que le detecteur a identifie" -- voir decision utilisateur).
[[nodiscard]] inline bool quality_has_raw_seventh(chord_detector::ChordQuality quality) {
    static const auto& lib = chord_detector::ChordTemplateLibrary::built_in_default();
    for (const auto& tpl : lib.templates()) {
        if (tpl.quality != quality) continue;
        for (auto interval : tpl.intervals) {
            if (interval == 9 || interval == 10 || interval == 11) return true;
        }
    }
    return false;
}

// Construit un jeu de notes MIDI simple et non ambigu representant `chord`,
// destine au canal maitre de BackupBand -- PAS un voicing musical arrange
// (pas de conduite des voix, pas de style nomme) : juste les tons
// REELLEMENT presents dans l'accord detecte (fondamentale, tierce ou son
// substitut definitionnel comme la quarte d'un sus4, quinte, et la
// septieme SEULEMENT si le gabarit brut en contient vraiment une -- jamais
// une 7e "de convention" inventee, qui distordrait ce que le detecteur a
// reellement identifie), places dans un registre fixe autour de `base_note`,
// en position resserree ascendante.
[[nodiscard]] inline std::vector<std::uint8_t> chord_to_bb_notes(
    const Chord& chord, const voicing_engine::VoicingEngine& engine, std::uint8_t base_note = 48) {
    std::vector<std::uint8_t> notes;
    int previous = -1;

    std::vector<HarmonicRole> roles_to_try = {HarmonicRole::Root, HarmonicRole::Third, HarmonicRole::Fifth};
    if (quality_has_raw_seventh(chord.quality)) roles_to_try.push_back(HarmonicRole::Seventh);

    for (HarmonicRole role : roles_to_try) {
        int interval;
        try {
            interval = engine.interval_for_role(chord.quality, role);
        } catch (const std::invalid_argument&) {
            continue;  // role absent pour cette qualite (ex. pas de tierce sur un sus4 -- rarissime ici)
        }
        const int pitch_class = ((static_cast<int>(chord.root) + interval) % 12 + 12) % 12;
        int candidate = pitch_class;
        // Position resserree ascendante : chaque note strictement au-dessus
        // de la precedente, ancree autour de base_note pour la premiere.
        if (previous < 0) {
            const int octave = static_cast<int>(base_note) - pitch_class;
            candidate = pitch_class + 12 * static_cast<int>(std::lround(octave / 12.0));
        } else {
            while (candidate <= previous) candidate += 12;
        }
        candidate = std::clamp(candidate, 0, 127);
        notes.push_back(static_cast<std::uint8_t>(candidate));
        previous = candidate;
    }
    return notes;
}

}  // namespace arranger::bb_bridge
