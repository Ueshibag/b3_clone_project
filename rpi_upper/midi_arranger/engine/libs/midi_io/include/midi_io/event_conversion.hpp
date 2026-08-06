#pragma once
#include "midi_io/midi_event.hpp"
#include "pattern_sequencer/pattern_sequencer.hpp"

namespace arranger::midi_io {

// Un ScheduledNoteEvent (note + durée) devient deux MidiOutputEvent distincts
// -- un Note On envoyé à `start_ms`, un Note Off envoyé à `start_ms +
// duration_ms` -- puisque MIDI n'a pas de notion de durée, seulement des
// paires Note On/Off. La planification réelle de ces deux envois dans le
// temps est du ressort du driver temps réel (engine/app), pas de ce module :
// ces fonctions ne font que la conversion.
[[nodiscard]] MidiOutputEvent to_note_on(const pattern_sequencer::ScheduledNoteEvent& event);
[[nodiscard]] MidiOutputEvent to_note_off(const pattern_sequencer::ScheduledNoteEvent& event);

}  // namespace arranger::midi_io
