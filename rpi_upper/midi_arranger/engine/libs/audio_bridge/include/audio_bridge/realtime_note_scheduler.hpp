#pragma once
#include <chrono>
#include <cstdint>
#include <map>
#include <set>
#include <utility>
#include <vector>

#include "midi_io/midi_port.hpp"
#include "pattern_sequencer/pattern_sequencer.hpp"

namespace arranger::audio_bridge {

// Transforme un rendu de pattern (ScheduledNoteEvent, horodatage relatif au
// début de la boucle) en véritables Note On/Off envoyés via un MidiPort au
// bon instant réel -- c'est la dernière étape de la chaîne
// pattern_sequencer -> humanize_engine -> audio_bridge -> synthé.
//
// Usage prévu (boucle temps réel dans engine/app) :
//   1. À chaque fin de cycle, transport_fsm::advance_to_next_pattern() donne
//      le prochain pattern_id, pattern_sequencer le rend, humanize_engine
//      l'humanise, puis enqueue_render(events, loop_start = maintenant) sur
//      cette classe.
//   2. tick(now) est appelé aussi souvent que possible (ex. toutes les
//      quelques millisecondes) pour envoyer les événements dont l'heure est
//      arrivée.
//
// enqueue_render() AJOUTE les événements à la file plutôt que de la
// remplacer : les Note Off d'un rendu précédent qui n'ont pas encore été
// envoyés ne sont jamais perdus (pas de notes "collées" lors d'un
// enchaînement normal de cycles). Pour un arrêt franc (coupure immédiate,
// ex. bouton stop d'urgence), voir all_notes_off().
class RealtimeNoteScheduler {
public:
    explicit RealtimeNoteScheduler(midi_io::MidiPort& port);

    void enqueue_render(const std::vector<pattern_sequencer::ScheduledNoteEvent>& events,
                        std::chrono::steady_clock::time_point loop_start);

    // Envoie tous les Note On/Off dont l'heure planifiée est <= now.
    void tick(std::chrono::steady_clock::time_point now);

    // Envoie immédiatement un Note Off pour chaque note actuellement active
    // (Note On envoyé, Note Off pas encore atteint), puis annule tous les
    // événements encore en attente dans la file -- pour un arrêt franc.
    void all_notes_off();

    [[nodiscard]] std::size_t pending_count() const { return queue_.size(); }

private:
    midi_io::MidiPort& port_;
    std::multimap<std::chrono::steady_clock::time_point, midi_io::MidiOutputEvent> queue_;
    std::set<std::pair<std::uint8_t, std::uint8_t>> currently_on_;  // (channel, note)
};

}  // namespace arranger::audio_bridge
