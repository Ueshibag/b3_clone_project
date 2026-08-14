#include "metronome/metronome.hpp"

#include <algorithm>

namespace arranger::metronome {

int beats_per_bar(Meter meter) { return meter == Meter::ThreeFour ? 3 : 4; }

Metronome::Metronome(double initial_tempo_bpm, std::uint8_t accent_note, std::uint8_t regular_note)
    : tempo_bpm_(std::clamp(initial_tempo_bpm, kMinTempoBpm, kMaxTempoBpm)),
      accent_note_(accent_note),
      regular_note_(regular_note) {}

void Metronome::set_tempo_bpm(double bpm) { tempo_bpm_ = std::clamp(bpm, kMinTempoBpm, kMaxTempoBpm); }

void Metronome::set_meter(Meter meter) {
    meter_ = meter;
    current_beat_ = 0;
}

void Metronome::start(std::chrono::steady_clock::time_point bar_start_time) {
    running_ = true;
    current_beat_ = 0;
    next_click_time_ = bar_start_time;
    bar_reference_time_ = bar_start_time;
    has_active_note_ = false;
}

std::optional<midi_io::MidiOutputEvent> Metronome::stop() {
    running_ = false;
    if (!has_active_note_) return std::nullopt;
    has_active_note_ = false;
    return midi_io::MidiOutputEvent{kMidiChannel, active_note_, 0, false};
}

std::vector<midi_io::MidiOutputEvent> Metronome::tick(std::chrono::steady_clock::time_point now) {
    std::vector<midi_io::MidiOutputEvent> events;
    if (!running_) return events;

    while (next_click_time_ <= now) {
        if (has_active_note_) {
            events.push_back(midi_io::MidiOutputEvent{kMidiChannel, active_note_, 0, false});
            has_active_note_ = false;
        }

        // Doit être mis à jour ICI (au moment où le temps 0 sonne réellement),
        // PAS après l'incrémentation de current_beat_ en fin de boucle : sinon
        // bar_reference_time_ pointerait déjà vers le début de la mesure
        // SUIVANTE dès l'instant où le clic du DERNIER temps de la mesure
        // courante vient de jouer -- alors que `now` n'a pas encore atteint
        // cet instant. current_beat_index() (bar_timing.cpp), qui compare
        // `now` à cette référence pour calculer le temps à afficher sur les
        // LEDs, retombait alors immédiatement sur le temps 0 pendant toute la
        // durée du dernier temps de la mesure, qui n'était donc jamais
        // rapporté (ex. le 4e temps en 4/4, le 3e en 3/4 -- voir bug rapporté).
        if (current_beat_ == 0) bar_reference_time_ = next_click_time_;

        const bool accent = (current_beat_ == 0);
        const std::uint8_t note = accent ? accent_note_ : regular_note_;
        const std::uint8_t velocity = accent ? std::uint8_t{110} : std::uint8_t{85};
        events.push_back(midi_io::MidiOutputEvent{kMidiChannel, note, velocity, true});
        active_note_ = note;
        has_active_note_ = true;

        const double ms_per_beat = 60000.0 / tempo_bpm_;
        next_click_time_ += std::chrono::duration_cast<std::chrono::steady_clock::duration>(
            std::chrono::duration<double, std::milli>(ms_per_beat));
        current_beat_ = (current_beat_ + 1) % beats_per_bar(meter_);
    }

    return events;
}

}  // namespace arranger::metronome
