#pragma once
#include <cstdint>

#include "chord_detector/note_hold_tracker.hpp"
#include "midi_io/midi_event.hpp"

namespace arranger::midi_io {

// Distribue un événement d'entrée vers le détecteur d'accords, en filtrant
// par canal MIDI : seul `channel` alimente le tracker fourni -- l'appelant
// route ainsi le même flux d'événements vers deux trackers indépendants
// (un par clavier), les accords pouvant apparaître sur l'un ou l'autre
// selon la partition -- voir chord_detector::reconcile_chord et
// docs/specs/spec_detecteur_accords.md §8.2. Chaque clavier est de toute
// façon AUSSI routé directement vers setBfree via pw-link (le fan-out se
// fait au niveau système, pas ici) ; le pédalier ne participe pas à la
// détection d'accord (décision actée dans la même spec).
//
// Fonction pure au sens où elle n'a d'autre effet de bord que d'appeler
// note_on/note_off sur le tracker fourni -- testable sans matériel MIDI réel
// avec de simples MidiInputEvent construits à la main.
void dispatch_input_event(const MidiInputEvent& event, std::uint8_t channel,
                           chord_detector::NoteHoldTracker& tracker);

}  // namespace arranger::midi_io
