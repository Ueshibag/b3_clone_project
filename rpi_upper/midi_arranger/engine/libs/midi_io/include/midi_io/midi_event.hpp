#pragma once
#include <chrono>
#include <cstdint>

namespace arranger::midi_io {

// Un événement Note On/Off reçu en temps réel (typiquement en provenance de
// l'Arduino Due via pw-link, sur le port d'entrée du séquenceur ALSA).
struct MidiInputEvent {
    std::uint8_t channel;   // 0-15
    std::uint8_t note;      // 0-127
    std::uint8_t velocity;  // 0-127
    bool is_note_on;        // false = Note Off (ou Note On vélocité 0, équivalent standard)
    std::chrono::steady_clock::time_point timestamp;
};

// Un événement Note On/Off à émettre en temps réel (typiquement vers le
// synthé d'accompagnement via audio_bridge).
struct MidiOutputEvent {
    std::uint8_t channel;
    std::uint8_t note;
    std::uint8_t velocity;
    bool is_note_on;
};

}  // namespace arranger::midi_io
