#pragma once
// chord_bridge.hpp
//
// Convertit notre propre chord_detector::Chord (detection deja bien
// eprouvee -- corpus de 288 cas, conciliation double-clavier, mode
// sustain, voir docs/midi_arranger/) vers cadenza::midi::Chord, pour
// alimenter style_orchestrator::StyleOrchestrator::set_chord() -- voir
// decisions.md pour le choix de garder NOTRE detection d'accord plutot que
// celle de cadenza_core (ArrangerMidiRouter/ChordRecognizer) : la notre
// est deja testee/validee, remplacer une piece qui fonctionne deja bien
// n'apportait rien ici -- seule la partie "rendu du pattern" (transposition/
// voicing) beneficie de cadenza_core.

#include "Midi/ChordRecognizer.h"
#include "chord_detector/chord.hpp"

namespace arranger::style_orchestrator {

// Correspondance directe pour les 23 qualites communes aux deux systemes.
// Un seul cas sans equivalent exact : Maj7Flat5 (septieme majeure avec
// quinte diminuee) n'existe pas dans la liste de cadenza_core -- repli sur
// Major7 (abandonne l'alteration de quinte, garde la famille d'accord la
// plus proche). Aucun des styles deja construits cette session n'utilise
// cette qualite -- a revisiter si un futur style la rend necessaire.
inline cadenza::midi::ChordQuality to_cadenza_quality(chord_detector::ChordQuality q) {
    using Ours = chord_detector::ChordQuality;
    using Theirs = cadenza::midi::ChordQuality;
    switch (q) {
        case Ours::Maj:          return Theirs::Major;
        case Ours::Maj7:         return Theirs::Major7;
        case Ours::Six:          return Theirs::Major6;
        case Ours::Dom7:         return Theirs::Dominant7;
        case Ours::Dom9:         return Theirs::Dominant9;
        case Ours::Dom13:        return Theirs::Dominant13;
        case Ours::Min:          return Theirs::Minor;
        case Ours::Min7:         return Theirs::Minor7;
        case Ours::Min6:         return Theirs::Minor6;
        case Ours::MinMaj7:      return Theirs::MinorMajor7;
        case Ours::Diminished:   return Theirs::Diminished;
        case Ours::HalfDiminished: return Theirs::HalfDiminished7;
        case Ours::Diminished7:  return Theirs::Diminished7;
        case Ours::Augmented:    return Theirs::Augmented;
        case Ours::Sus4:         return Theirs::Sus4;
        case Ours::Dom7Sus4:     return Theirs::Dominant7sus4;
        case Ours::Add9:         return Theirs::MajorAdd9;
        case Ours::Dom7Flat9:    return Theirs::Dominant7b9;
        case Ours::Dom7Sharp9:   return Theirs::Dominant7s9;
        case Ours::Dom7Sharp11:  return Theirs::Dominant7s11;
        case Ours::Dom7Sharp5:   return Theirs::Augmented7;   // 7#5 == 7aug, meme accord
        case Ours::Dom7Flat5:    return Theirs::Dominant7b5;
        case Ours::Maj7Flat5:    return Theirs::Major7;       // repli, voir commentaire ci-dessus
        case Ours::Maj7Sharp5:   return Theirs::AugmentedMajor7;
    }
    return Theirs::Major;  // inatteignable si le switch ci-dessus reste exhaustif
}

inline cadenza::midi::Chord to_cadenza_chord(const chord_detector::Chord& chord) {
    cadenza::midi::Chord result;
    result.rootPitchClass = chord.root;
    result.quality = to_cadenza_quality(chord.quality);
    return result;
}

}  // namespace arranger::style_orchestrator
