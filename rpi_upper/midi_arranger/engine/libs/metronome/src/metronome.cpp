#include "metronome/metronome.hpp"

#include <algorithm>

namespace arranger::metronome {

int beats_per_bar(Meter meter) { return meter == Meter::ThreeFour ? 3 : 4; }

Metronome::Metronome(double initial_tempo_bpm)
    : tempo_bpm_(std::clamp(initial_tempo_bpm, kMinTempoBpm, kMaxTempoBpm)) {}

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
    return midi_io::MidiOutputEvent{9, active_note_, 0, false};
}

std::vector<midi_io::MidiOutputEvent> Metronome::tick(std::chrono::steady_clock::time_point now) {
    std::vector<midi_io::MidiOutputEvent> events;
    if (!running_) return events;

    while (next_click_time_ <= now) {
        if (has_active_note_) {
            events.push_back(midi_io::MidiOutputEvent{9, active_note_, 0, false});
            has_active_note_ = false;
        }

        const bool accent = (current_beat_ == 0);
        const std::uint8_t note = accent ? kAccentNote : kRegularNote;
        const std::uint8_t velocity = accent ? std::uint8_t{110} : std::uint8_t{85};
        events.push_back(midi_io::MidiOutputEvent{9, note, velocity, true});
        active_note_ = note;
        has_active_note_ = true;

        const double ms_per_beat = 60000.0 / tempo_bpm_;
        next_click_time_ += std::chrono::duration_cast<std::chrono::steady_clock::duration>(
            std::chrono::duration<double, std::milli>(ms_per_beat));
        current_beat_ = (current_beat_ + 1) % beats_per_bar(meter_);
        if (current_beat_ == 0) bar_reference_time_ = next_click_time_;
    }

    return events;
}

}  // namespace arranger::metronome
