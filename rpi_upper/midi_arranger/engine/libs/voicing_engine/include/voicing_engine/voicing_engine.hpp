#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "chord_detector/chord.hpp"
#include "chord_detector/chord_template.hpp"
#include "style_library/style.hpp"

namespace arranger::voicing_engine {

using chord_detector::Chord;
using chord_detector::ChordQuality;
using style_library::HarmonicRole;

// Extrait la classe de hauteur (0-11) de la fondamentale d'un symbole
// d'accord tel qu'écrit dans Pattern::reference_chord (ex. "Cmaj7" -> 0,
// "Ebm7" -> 3). Seule la fondamentale est lue ; le reste du symbole est
// ignoré (la qualité réelle du pattern de référence n'a pas besoin d'être
// reparsée ici, seuls les rôles par note comptent).
[[nodiscard]] std::uint8_t pitch_class_from_note_name(const std::string& note_name);

// Transpose une note écrite en mode ChordRelative (typiquement la basse,
// un rôle harmonique par note du pattern -- voir style_library::TrackRoles)
// vers l'accord cible détecté, en conservant le registre d'octave original
// de la note écrite. C'est la fonction appelée note par note pour les pistes
// dont TrackMode == ChordRelative.
//
// Ne gère pas HarmonicRole::ChromaticApproach : une note d'approche
// chromatique dépend de l'accord *suivant* (pas seulement du courant), ce
// qui nécessite un contexte que le voicing_engine seul n'a pas -- ce sera le
// rôle du pattern_sequencer, qui connaît la suite de la séquence.
[[nodiscard]] std::uint8_t transpose_chord_relative_note(std::uint8_t original_note,
                                                          HarmonicRole role,
                                                          std::uint8_t reference_root_pitch_class,
                                                          const Chord& target_chord);

// Calcule les hauteurs MIDI d'un voicing nommé (piano/guitare/cordes,
// TrackMode == ChordRelativeVoicing/ChordRelativePad) pour l'accord détecté,
// en lissant la conduite des voix par rapport au voicing précédent quand il
// a le même nombre de notes (déplacement minimal, comme un pianiste de jazz
// qui bouge le moins possible ses doigts d'un accord à l'autre).
//
// Styles supportés (voir docs/specs/spec_bibliotheque_styles.md) :
//   "shell_3_7"   : tierce + septième (guide tones, 2 notes)
//   "rootless_A"  : tierce, quinte, septième, neuvième (4 notes)
//   "rootless_B"  : septième, neuvième, tierce, quinte (4 notes, inversion de A)
//   "drop2"       : fondamentale, tierce, quinte, septième en position
//                   "drop 2" (2e note en partant du haut descendue d'une octave)
//   "triad_close" : fondamentale, tierce, quinte en position resserrée
//                   (utilisé par défaut pour les nappes de cordes)
class VoicingEngine {
public:
    VoicingEngine();

    [[nodiscard]] std::vector<std::uint8_t> compute_voicing(
        const std::string& voicing_style, const Chord& chord,
        const std::vector<std::uint8_t>& previous_voicing = {}) const;

    // Interval en demi-tons depuis la fondamentale pour un rôle donné, selon
    // la qualité d'accord réelle. Expose publiquement le mécanisme utilisé en
    // interne par compute_voicing et transpose_chord_relative_note, pour
    // qu'il soit testable indépendamment.
    //
    // Lève std::invalid_argument si le rôle n'est pas réalisable pour cette
    // qualité (cas de HarmonicRole::ChromaticApproach, qui n'est jamais
    // géré ici -- voir la note plus haut).
    [[nodiscard]] int interval_for_role(ChordQuality quality, HarmonicRole role) const;

private:
    chord_detector::ChordTemplateLibrary template_library_;
};

}  // namespace arranger::voicing_engine
