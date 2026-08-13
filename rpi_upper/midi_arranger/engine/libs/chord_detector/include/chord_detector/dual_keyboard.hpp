#pragma once
#include <chrono>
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
// deux simultanément, on prend celui dont la confirmation (NoteHoldTracker::
// last_confirmed_at) est la plus récente -- PAS le plus confiant par valeur
// brute : une triade complète quelconque score toujours confidence == 1.0,
// donc comparer les confidences aboutit à une égalité systématique dès que
// les deux claviers tiennent un accord simple simultanément (cas très
// fréquent avec sustain_mode actif : un accord "gardé en mémoire" sur un
// clavier ne doit pas masquer indéfiniment un accord fraîchement joué sur
// l'autre). En cas d'égalité stricte des horodatages (quasi jamais en
// pratique), l'upper départage, par cohérence avec la convention historique.
// Si aucun accord confiant n'est tenu, on renvoie le dernier accord connu
// (le plus récemment confirmé des deux) marqué "non tenu" -- pour laisser
// l'arrangeur continuer dessus (basse/batterie), voir note_hold_tracker.hpp.
//
// Fonction pure, testable sans MIDI ni temps réel.
[[nodiscard]] CombinedChordState reconcile_chord(
    const std::optional<Chord>& lower_chord, bool lower_held,
    std::chrono::steady_clock::time_point lower_confirmed_at,
    const std::optional<Chord>& upper_chord, bool upper_held,
    std::chrono::steady_clock::time_point upper_confirmed_at);

}  // namespace arranger::chord_detector
