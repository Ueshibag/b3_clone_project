#include "pattern_sequencer/pattern_sequencer.hpp"

#include <algorithm>
#include <map>
#include <stdexcept>

namespace arranger::pattern_sequencer {

using style_library::HarmonicRole;
using style_library::MidiNoteEvent;
using style_library::Pattern;
using style_library::TrackMode;

namespace {
std::uint8_t scale_velocity(std::uint8_t original, double volume) {
    const double scaled = static_cast<double>(original) * volume;
    return static_cast<std::uint8_t>(std::clamp(scaled, 1.0, 127.0));
}
}  // namespace

PatternSequencer::PatternSequencer(const style_library::Style& style) : style_(style) {
    for (const auto& [name, cfg] : style_.instruments) {
        (void)cfg;
        instrument_enabled_[name] = true;
        instrument_volume_[name] = 1.0;
    }
}

void PatternSequencer::set_instrument_enabled(const std::string& instrument_name, bool enabled) {
    instrument_enabled_[instrument_name] = enabled;
}

bool PatternSequencer::is_instrument_enabled(const std::string& instrument_name) const {
    auto it = instrument_enabled_.find(instrument_name);
    return it == instrument_enabled_.end() ? true : it->second;
}

void PatternSequencer::set_instrument_volume(const std::string& instrument_name, double volume) {
    if (volume < 0.0) {
        throw std::invalid_argument("PatternSequencer::set_instrument_volume: volume doit être >= 0 (reçu " +
                                     std::to_string(volume) + ")");
    }
    instrument_volume_[instrument_name] = volume;
}

double PatternSequencer::instrument_volume(const std::string& instrument_name) const {
    auto it = instrument_volume_.find(instrument_name);
    return it == instrument_volume_.end() ? 1.0 : it->second;
}

void PatternSequencer::set_master_volume(double volume) {
    if (volume < 0.0) {
        throw std::invalid_argument("PatternSequencer::set_master_volume: volume doit être >= 0 (reçu " +
                                     std::to_string(volume) + ")");
    }
    master_volume_ = volume;
}

void PatternSequencer::reset_voice_leading() { previous_voicing_.clear(); }

std::vector<ScheduledNoteEvent> PatternSequencer::render(const std::string& pattern_id,
                                                          double tempo_bpm,
                                                          const chord_detector::Chord& chord,
                                                          bool chord_held) {
    if (tempo_bpm <= 0.0) {
        throw std::invalid_argument("PatternSequencer::render: tempo_bpm doit être positif");
    }

    const Pattern* pattern_ptr = nullptr;
    try {
        pattern_ptr = &style_.pattern(pattern_id);
    } catch (const std::out_of_range&) {
        throw std::runtime_error("PatternSequencer::render: pattern inconnu: " + pattern_id);
    }
    const Pattern& pattern = *pattern_ptr;

    const double ms_per_tick = 60000.0 / tempo_bpm / pattern.ticks_per_quarter_note;

    std::vector<ScheduledNoteEvent> output;

    for (const auto& track : pattern.tracks) {
        if (!is_instrument_enabled(track.instrument_name)) continue;

        const bool is_chord_voice_track = track.roles.mode == TrackMode::ChordRelativeVoicing ||
                                           track.roles.mode == TrackMode::ChordRelativePad;
        if (is_chord_voice_track && !chord_held) continue;  // suspendu, voir docs/specs/ §8

        auto instrument_it = style_.instruments.find(track.instrument_name);
        if (instrument_it == style_.instruments.end()) {
            throw std::runtime_error("PatternSequencer::render: instrument \"" + track.instrument_name +
                                      "\" absent de style.instruments");
        }
        const std::uint8_t channel = instrument_it->second.channel;
        const double volume = instrument_volume(track.instrument_name) * master_volume_;

        switch (track.roles.mode) {
            case TrackMode::Absolute: {
                for (const auto& n : track.midi.notes) {
                    output.push_back({track.instrument_name, channel, n.note, scale_velocity(n.velocity, volume),
                                       n.tick_on * ms_per_tick,
                                       static_cast<double>(n.duration_ticks()) * ms_per_tick});
                }
                break;
            }

            case TrackMode::ChordRelative: {
                if (pattern.reference_chord.empty()) {
                    throw std::runtime_error("PatternSequencer::render: pattern \"" + pattern_id +
                                              "\" n'a pas de reference_chord, requis pour la piste \"" +
                                              track.instrument_name + "\" (mode chord_relative)");
                }
                const std::uint8_t reference_root =
                    voicing_engine::pitch_class_from_note_name(pattern.reference_chord);

                for (const auto& n : track.midi.notes) {
                    auto role_it = track.roles.note_roles.find(n.note);
                    const HarmonicRole role = role_it != track.roles.note_roles.end()
                                                   ? role_it->second
                                                   : track.roles.default_role;
                    const std::uint8_t out_note =
                        voicing_engine::transpose_chord_relative_note(n.note, role, reference_root, chord);

                    output.push_back({track.instrument_name, channel, out_note, scale_velocity(n.velocity, volume),
                                       n.tick_on * ms_per_tick,
                                       static_cast<double>(n.duration_ticks()) * ms_per_tick});
                }
                break;
            }

            case TrackMode::ChordRelativeVoicing:
            case TrackMode::ChordRelativePad: {
                // Les notes jouées au même instant dans le pattern forment un
                // seul "hit" d'accord : on les regroupe par tick_on pour
                // calculer un unique voicing par hit.
                std::map<std::uint32_t, std::vector<MidiNoteEvent>> groups;
                for (const auto& n : track.midi.notes) groups[n.tick_on].push_back(n);

                std::vector<std::uint8_t>& previous = previous_voicing_[track.instrument_name];

                for (auto& [tick_on, group] : groups) {
                    (void)tick_on;
                    std::sort(group.begin(), group.end(),
                              [](const MidiNoteEvent& a, const MidiNoteEvent& b) { return a.note < b.note; });

                    std::vector<std::uint8_t> voicing =
                        voicing_engine_.compute_voicing(track.roles.voicing_style, chord, previous);

                    if (voicing.size() != group.size()) {
                        throw std::runtime_error(
                            "PatternSequencer::render: le voicing \"" + track.roles.voicing_style +
                            "\" produit " + std::to_string(voicing.size()) + " note(s) mais le pattern \"" +
                            pattern_id + "\" (piste \"" + track.instrument_name + "\") en écrit " +
                            std::to_string(group.size()) + " simultanément");
                    }

                    previous = voicing;  // mémorisé pour l'appel suivant (conduite des voix)

                    for (std::size_t i = 0; i < group.size(); ++i) {
                        const auto& n = group[i];
                        output.push_back({track.instrument_name, channel, voicing[i], scale_velocity(n.velocity, volume),
                                           n.tick_on * ms_per_tick,
                                           static_cast<double>(n.duration_ticks()) * ms_per_tick});
                    }
                }
                break;
            }
        }
    }

    std::stable_sort(output.begin(), output.end(),
                      [](const ScheduledNoteEvent& a, const ScheduledNoteEvent& b) {
                          return a.start_ms < b.start_ms;
                      });

    return output;
}

}  // namespace arranger::pattern_sequencer
