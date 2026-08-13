#include "chord_detector/note_hold_tracker.hpp"

#include <set>

namespace arranger::chord_detector {

NoteHoldTracker::NoteHoldTracker(ChordAnalyzer analyzer,
                                  std::chrono::milliseconds stabilization_window)
    : analyzer_(std::move(analyzer)), stabilization_window_(stabilization_window) {}

void NoteHoldTracker::note_on(std::uint8_t midi_note, std::uint8_t velocity,
                               std::chrono::steady_clock::time_point timestamp) {
    active_notes_[midi_note] = velocity;
    last_change_time_ = timestamp;
    stabilized_since_last_change_ = false;
}

void NoteHoldTracker::note_off(std::uint8_t midi_note,
                                std::chrono::steady_clock::time_point timestamp) {
    active_notes_.erase(midi_note);
    last_change_time_ = timestamp;
    stabilized_since_last_change_ = false;
}

void NoteHoldTracker::set_sustain_mode(bool enabled) { sustain_mode_ = enabled; }

std::optional<ChordChangedEvent> NoteHoldTracker::poll(std::chrono::steady_clock::time_point now) {
    if (stabilized_since_last_change_) return std::nullopt;

    if (now - last_change_time_ < stabilization_window_) {
        return std::nullopt;  // encore dans la fenêtre de stabilisation
    }

    // On considère l'état courant comme évalué, que le poll produise ou non
    // un événement -- évite de ré-émettre en boucle tant qu'aucune nouvelle
    // note on/off n'arrive.
    stabilized_since_last_change_ = true;

    if (active_notes_.empty()) {
        const bool new_held = sustain_mode_;  // sustain_mode maintient l'accord "tenu"
        if (new_held == chord_currently_held_) {
            return std::nullopt;  // pas de changement à signaler
        }
        chord_currently_held_ = new_held;
        if (!current_chord_.has_value()) return std::nullopt;  // rien n'a jamais été détecté
        last_confirmed_at_ = now;
        return ChordChangedEvent{*current_chord_, chord_currently_held_, now};
    }

    std::set<std::uint8_t> pitch_classes;
    for (const auto& [note, velocity] : active_notes_) {
        (void)velocity;
        pitch_classes.insert(static_cast<std::uint8_t>(note % 12));
    }
    // `active_notes_` est une std::map triée par clé : la première entrée est
    // la note MIDI la plus grave réellement tenue.
    const std::uint8_t bass_note = active_notes_.begin()->first;
    const std::uint8_t bass_pitch_class = static_cast<std::uint8_t>(bass_note % 12);

    auto candidate = analyzer_.analyze(pitch_classes, bass_pitch_class, current_chord_);
    if (!candidate.has_value()) return std::nullopt;

    const bool chord_changed = !current_chord_.has_value() ||
                                current_chord_->root != candidate->root ||
                                current_chord_->quality != candidate->quality ||
                                current_chord_->bass != candidate->bass;
    const bool held_changed = !chord_currently_held_;

    chord_currently_held_ = true;

    if (!chord_changed && !held_changed) return std::nullopt;

    current_chord_ = candidate;
    last_confirmed_at_ = now;
    return ChordChangedEvent{*current_chord_, true, now};
}

}  // namespace arranger::chord_detector
