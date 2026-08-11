#pragma once
#include <optional>

#include "chord_detector/chord.hpp"

namespace arranger::chord_detector {

struct CombinedChordState {
    std::optional<Chord> chord;
    bool held = false;
    bool operator==(const CombinedChordState&) const = default;
};

// Seuil de confiance en-dessous duquel un "accord" détecté est trop
// ambigu pour être considéré réel (ex. une seule note de ligne de basse,
// qui matche faiblement un template quelconque -- confidence ~0.36 mesurée
// empiriquement contre 1.0 pour un vrai accord à 3+ notes). Voir
// docs/specs/spec_detecteur_accords.md.
inline constexpr double kMinChordConfidence = 0.6;

// Concilie les états de détection des deux claviers (les accords peuvent
// apparaître sur l'un ou l'autre selon la partition -- main gauche en
// accords/main droite en mélodie, ou l'inverse avec basse à gauche -- voir
// décision utilisateur) en UN seul état à utiliser aussi bien pour
// l'affichage dashboard que pour l'harmonisation de l'arrangeur.
//
// Règle : si un seul clavier a un accord confiant tenu, on le prend. Si les
// deux simultanément (rare mais possible), on prend le plus confiant, le
// clavier supérieur départageant une éventuelle égalité stricte (main
// droite generalement porteuse de l'harmonie principale). Si aucun accord
// confiant n'est tenu, on renvoie le dernier accord connu (n'importe lequel
// des deux) marqué "non tenu" -- pour laisser l'arrangeur continuer dessus
// (basse/batterie), voir note_hold_tracker.hpp.
//
// Fonction pure, testable sans MIDI ni temps réel.
[[nodiscard]] CombinedChordState reconcile_chord(const std::optional<Chord>& lower_chord, bool lower_held,
                                                   const std::optional<Chord>& upper_chord, bool upper_held);

}  // namespace arranger::chord_detector
