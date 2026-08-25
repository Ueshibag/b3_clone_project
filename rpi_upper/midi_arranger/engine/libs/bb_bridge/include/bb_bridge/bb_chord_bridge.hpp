#pragma once
#include <chrono>
#include <cstdint>
#include <vector>

#include "bb_bridge/bb_bridge_chord.hpp"
#include "chord_detector/chord_analyzer.hpp"
#include "chord_detector/dual_keyboard.hpp"
#include "chord_detector/note_hold_tracker.hpp"
#include "midi_io/input_dispatch.hpp"
#include "midi_io/midi_port.hpp"
#include "voicing_engine/voicing_engine.hpp"

namespace arranger::bb_bridge {

// Reconcilie en temps reel les accords des deux claviers (comme le fait
// notre propre moteur, voir dual_keyboard.hpp) et les retransmet, sous
// forme de notes MIDI propres et non ambigues, sur le canal maitre de
// BackupBand -- qui ne sait nativement reconcilier deux canaux separes
// (voir docs/decisions.md). Ecrite contre l'interface MidiPort abstraite
// (pas AlsaSequencerPort directement) pour rester testable avec
// FakeMidiPort, meme principe que le reste du moteur.
class BBChordBridge {
public:
    BBChordBridge(std::uint8_t lower_channel, std::uint8_t upper_channel, std::uint8_t master_channel,
                  chord_detector::ChordAnalyzer analyzer)
        : lower_channel_(lower_channel),
          upper_channel_(upper_channel),
          master_channel_(master_channel),
          lower_tracker_(analyzer),
          upper_tracker_(analyzer) {}

    // Une iteration : consomme tous les evenements d'entree disponibles sur
    // `port`, avance l'etat des deux trackers, et emet vers `port` les
    // changements necessaires sur le canal maitre. A appeler en boucle.
    void tick(midi_io::MidiPort& port, std::chrono::steady_clock::time_point now) {
        while (auto event = port.poll_input()) {
            midi_io::dispatch_input_event(*event, lower_channel_, lower_tracker_);
            midi_io::dispatch_input_event(*event, upper_channel_, upper_tracker_);
        }

        (void)lower_tracker_.poll(now);
        (void)upper_tracker_.poll(now);

        const auto combined = chord_detector::reconcile_chord(
            lower_tracker_.current_chord(), lower_tracker_.is_chord_held(), lower_tracker_.last_confirmed_at(),
            upper_tracker_.current_chord(), upper_tracker_.is_chord_held(), upper_tracker_.last_confirmed_at());

        if (combined == last_state_) return;

        // Eteint les notes precedemment envoyees avant d'en envoyer de
        // nouvelles -- jamais superposer deux accords sur le canal maitre.
        for (auto note : last_sent_notes_) {
            port.send_output({master_channel_, note, 0, false});
        }
        last_sent_notes_.clear();

        if (combined.held && combined.chord.has_value()) {
            last_sent_notes_ = chord_to_bb_notes(*combined.chord, voicing_engine_);
            for (auto note : last_sent_notes_) {
                port.send_output({master_channel_, note, 100, true});
            }
        }

        last_state_ = combined;
    }

    [[nodiscard]] const std::vector<std::uint8_t>& last_sent_notes() const { return last_sent_notes_; }
    [[nodiscard]] const chord_detector::CombinedChordState& last_state() const { return last_state_; }

private:
    std::uint8_t lower_channel_;
    std::uint8_t upper_channel_;
    std::uint8_t master_channel_;
    chord_detector::NoteHoldTracker lower_tracker_;
    chord_detector::NoteHoldTracker upper_tracker_;
    voicing_engine::VoicingEngine voicing_engine_;
    chord_detector::CombinedChordState last_state_;
    std::vector<std::uint8_t> last_sent_notes_;
};

}  // namespace arranger::bb_bridge
