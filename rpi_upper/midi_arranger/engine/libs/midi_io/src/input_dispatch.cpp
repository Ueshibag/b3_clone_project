#include "midi_io/input_dispatch.hpp"

namespace arranger::midi_io {

void dispatch_input_event(const MidiInputEvent& event, std::uint8_t channel,
                           chord_detector::NoteHoldTracker& tracker) {
    if (event.channel != channel) return;  // hors perimetre : autre clavier ou pedalier

    if (event.is_note_on) {
        tracker.note_on(event.note, event.velocity, event.timestamp);
    } else {
        tracker.note_off(event.note, event.timestamp);
    }
}

}  // namespace arranger::midi_io
