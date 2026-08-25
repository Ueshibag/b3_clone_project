// bb_chord_bridge.cpp
//
// Pont temps réel : réconcilie les accords des deux claviers de l'orgue
// (comme le fait notre propre moteur, voir chord_detector::reconcile_chord)
// et les retransmet, sous forme de notes MIDI propres et non ambiguës, sur
// le canal maître de BackupBand (BackupBandNoGui) -- BB ne sachant
// nativement réconcilier deux canaux séparés (voir docs/decisions.md).
//
// Usage:
//   bb_chord_bridge --lower-channel 1 --upper-channel 0 --master-channel 1
//
// Validation manuelle sur le RPi5 cible (même esprit que
// AlsaSequencerPort, non testable en CI -- nécessite /dev/snd/seq réel) :
//   - `aconnect -l` pour vérifier que le client "bb_chord_bridge" apparaît
//     avec ses deux ports (bb_chord_bridge_in / bb_chord_bridge_out)
//   - router les deux claviers vers bb_chord_bridge_in (aconnect)
//   - router bb_chord_bridge_out vers l'entrée MIDI de BackupBandNoGui
//   - `aseqdump -p bb_chord_bridge_out` pour observer les notes émises en
//     jouant un accord sur chaque clavier tour à tour
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

#include "bb_bridge/bb_chord_bridge.hpp"
#include "chord_detector/chord_analyzer.hpp"
#include "chord_detector/chord_template.hpp"
#include "midi_io/alsa_sequencer_port.hpp"

using namespace arranger;
using Clock = std::chrono::steady_clock;

namespace {

void print_usage() {
    std::cerr << "Usage: bb_chord_bridge --lower-channel N --upper-channel N --master-channel N\n";
}

}  // namespace

int main(int argc, char** argv) {
    int lower_channel = -1, upper_channel = -1, master_channel = -1;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        auto next = [&]() -> int {
            if (i + 1 >= argc) throw std::runtime_error("Argument manquant après " + arg);
            return std::stoi(argv[++i]);
        };
        try {
            if (arg == "--lower-channel") lower_channel = next();
            else if (arg == "--upper-channel") upper_channel = next();
            else if (arg == "--master-channel") master_channel = next();
            else {
                std::cerr << "Argument inconnu: " << arg << "\n";
                print_usage();
                return 1;
            }
        } catch (const std::exception& e) {
            std::cerr << "Erreur: " << e.what() << "\n";
            print_usage();
            return 1;
        }
    }

    if (lower_channel < 0 || lower_channel > 15 || upper_channel < 0 || upper_channel > 15 ||
        master_channel < 0 || master_channel > 15) {
        print_usage();
        return 1;
    }

    try {
        midi_io::AlsaSequencerPort port("bb_chord_bridge");

        bb_bridge::BBChordBridge bridge(
            static_cast<std::uint8_t>(lower_channel), static_cast<std::uint8_t>(upper_channel),
            static_cast<std::uint8_t>(master_channel),
            chord_detector::ChordAnalyzer(chord_detector::ChordTemplateLibrary::built_in_default()));

        std::cout << "bb_chord_bridge démarré -- lower=" << lower_channel << " upper=" << upper_channel
                  << " master=" << master_channel << "\n";
        std::cout << "Ports ALSA : entrée=" << port.input_port_id() << " sortie=" << port.output_port_id()
                  << " (voir aconnect -l)\n";

        while (true) {
            bridge.tick(port, Clock::now());
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    } catch (const std::exception& e) {
        std::cerr << "Erreur: " << e.what() << "\n";
        return 1;
    }

    return 0;
}
