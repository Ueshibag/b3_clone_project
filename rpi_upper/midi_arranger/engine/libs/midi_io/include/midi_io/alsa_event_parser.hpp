#pragma once
#include <alsa/asoundlib.h>

#include <chrono>
#include <optional>

#include "midi_io/midi_event.hpp"

namespace arranger::midi_io {

// Fonction pure : convertit un snd_seq_event_t brut en MidiInputEvent, ou
// std::nullopt si l'événement n'est pas une Note On/Off (les autres types
// -- control change, program change, etc. -- sont ignorés, hors périmètre
// actuel de l'arrangeur).
//
// Le timestamp est injecté par l'appelant plutôt que lu depuis l'horloge
// système ici, pour garder cette fonction pure et testable de façon
// déterministe (voir tests/test_alsa_event_parser.cpp).
[[nodiscard]] std::optional<MidiInputEvent> parse_alsa_event(
    const snd_seq_event_t& event, std::chrono::steady_clock::time_point timestamp);

}  // namespace arranger::midi_io
