#include "midi_io/event_conversion.hpp"

namespace arranger::midi_io {

MidiOutputEvent to_note_on(const pattern_sequencer::ScheduledNoteEvent& event) {
    return MidiOutputEvent{event.channel, event.note, event.velocity, true};
}

MidiOutputEvent to_note_off(const pattern_sequencer::ScheduledNoteEvent& event) {
    return MidiOutputEvent{event.channel, event.note, 0, false};
}

}  // namespace arranger::midi_io
