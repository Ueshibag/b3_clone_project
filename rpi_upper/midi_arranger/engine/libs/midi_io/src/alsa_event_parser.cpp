#include "midi_io/alsa_event_parser.hpp"

namespace arranger::midi_io {

std::optional<MidiInputEvent> parse_alsa_event(const snd_seq_event_t& event,
                                                std::chrono::steady_clock::time_point timestamp) {
    if (event.type != SND_SEQ_EVENT_NOTEON && event.type != SND_SEQ_EVENT_NOTEOFF) {
        return std::nullopt;
    }

    MidiInputEvent result;
    result.channel = event.data.note.channel;
    result.note = event.data.note.note;
    result.velocity = event.data.note.velocity;
    // Convention MIDI standard : un Note On de vélocité 0 équivaut à un Note Off.
    result.is_note_on = (event.type == SND_SEQ_EVENT_NOTEON) && (event.data.note.velocity > 0);
    result.timestamp = timestamp;

    return result;
}

}  // namespace arranger::midi_io
