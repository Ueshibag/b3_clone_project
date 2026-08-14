// Outil CLI : style_player_cli
//
// Rend un style de la bibliothèque, avec une séquence d'accords donnée, en
// un fichier MIDI standard écoutable -- sans avoir besoin du matériel RPi5,
// de MIDI temps réel ou d'un clavier. C'est l'outil de test/validation
// "à l'oreille" prévu depuis la toute première spec de la bibliothèque de
// styles.
//
// Usage :
//   style_player_cli --style <dossier_style> --chords "Cmaj7:4,Dm7:4,G7:4,Cmaj7:4"
//                     --tempo 140 --out preview.mid [--volume "guitar:0.3,bass:1.5"]
//
// Le format de séquence d'accords est "Symbole:NombreDeCycles", séparés par
// des virgules. Un "cycle" correspond à un passage complet du pattern choisi
// par transport_fsm (typiquement une mesure, selon le style).
//
// --volume prend une liste "instrument:facteur" séparée par des virgules
// (1.0 = niveau d'origine) -- pratique pour valider à l'oreille le réglage
// de volume par instrument avant de le brancher sur le dashboard.
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "chord_detector/chord.hpp"
#include "humanize_engine/humanize_engine.hpp"
#include "pattern_sequencer/pattern_sequencer.hpp"
#include "style_library/midi_file.hpp"
#include "style_library/style_loader.hpp"
#include "transport_fsm/transport_fsm.hpp"
#include "voicing_engine/voicing_engine.hpp"

using namespace arranger;

namespace {

void print_usage() {
    std::cerr << "Usage: style_player_cli --style <dossier> --chords \"Cmaj7:4,Dm7:4\" "
                 "--tempo <bpm> --out <fichier.mid> [--volume \"guitar:0.3,bass:1.5\"]\n";
}

void apply_volume_spec(const std::string& spec, pattern_sequencer::PatternSequencer& sequencer) {
    std::stringstream ss(spec);
    std::string token;
    while (std::getline(ss, token, ',')) {
        auto colon = token.find(':');
        if (colon == std::string::npos) {
            throw std::runtime_error("--volume: format attendu \"instrument:facteur\", reçu: \"" + token + "\"");
        }
        std::string name = token.substr(0, colon);
        double factor = std::stod(token.substr(colon + 1));
        sequencer.set_instrument_volume(name, factor);
    }
}

std::uint8_t parse_root_and_strip(const std::string& symbol, std::string& remainder) {
    if (symbol.empty()) throw std::runtime_error("Symbole d'accord vide");
    std::string root_part(1, symbol[0]);
    std::size_t consumed = 1;
    if (symbol.size() > 1 && (symbol[1] == '#' || symbol[1] == 'b')) {
        root_part += symbol[1];
        consumed = 2;
    }
    remainder = symbol.substr(consumed);
    return voicing_engine::pitch_class_from_note_name(root_part);
}

chord_detector::ChordQuality parse_quality(const std::string& suffix) {
    using Q = chord_detector::ChordQuality;
    static const std::vector<std::pair<std::string, Q>> table = {
        {"maj7", Q::Maj7},   {"m7b5", Q::HalfDiminished},
        {"mMaj7", Q::MinMaj7}, {"minMaj7", Q::MinMaj7},
        {"m6", Q::Min6},      {"min6", Q::Min6},
        {"m7", Q::Min7},      {"min7", Q::Min7},
        {"dim7", Q::Diminished7}, {"dim", Q::Diminished},
        {"7sus4", Q::Dom7Sus4}, {"sus4", Q::Sus4}, {"sus", Q::Sus4},
        {"7b9", Q::Dom7Flat9}, {"7#9", Q::Dom7Sharp9},
        {"7#11", Q::Dom7Sharp11}, {"7#5", Q::Dom7Sharp5}, {"7b5", Q::Dom7Flat5},
        {"maj7b5", Q::Maj7Flat5}, {"maj7#5", Q::Maj7Sharp5},
        {"add9", Q::Add9},    {"aug", Q::Augmented}, {"+", Q::Augmented},
        {"13", Q::Dom13},     {"9", Q::Dom9},        {"7", Q::Dom7},
        {"6", Q::Six},        {"m", Q::Min},         {"min", Q::Min},
        {"-", Q::Min},        {"maj", Q::Maj},       {"", Q::Maj},
    };
    for (const auto& [key, quality] : table) {
        if (suffix == key) return quality;
    }
    throw std::runtime_error("Qualité d'accord non reconnue: \"" + suffix + "\"");
}

struct ChordStep {
    chord_detector::Chord chord;
    int cycles;
};

std::vector<ChordStep> parse_chord_sequence(const std::string& spec) {
    std::vector<ChordStep> steps;
    std::stringstream ss(spec);
    std::string token;
    while (std::getline(ss, token, ',')) {
        auto colon = token.find(':');
        if (colon == std::string::npos) {
            throw std::runtime_error("Format attendu \"Symbole:NombreDeCycles\", reçu: \"" + token + "\"");
        }
        std::string symbol = token.substr(0, colon);
        int cycles = std::stoi(token.substr(colon + 1));

        std::string quality_suffix;
        std::uint8_t root = parse_root_and_strip(symbol, quality_suffix);
        chord_detector::ChordQuality quality = parse_quality(quality_suffix);

        steps.push_back({chord_detector::Chord{root, quality, root, 1.0}, cycles});
    }
    if (steps.empty()) throw std::runtime_error("Séquence d'accords vide");
    return steps;
}

std::map<std::string, style_library::HumanizeParams> humanize_params_for_pattern(
    const style_library::Pattern& pattern) {
    std::map<std::string, style_library::HumanizeParams> result;
    for (const auto& track : pattern.tracks) result[track.instrument_name] = track.roles.humanize;
    return result;
}

}  // namespace

int main(int argc, char** argv) {
    std::string style_dir, chords_spec, out_path = "preview.mid", volume_spec;
    double tempo_bpm = 140.0;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc) throw std::runtime_error("Argument manquant après " + arg);
            return argv[++i];
        };
        try {
            if (arg == "--style") {
                style_dir = next();
            } else if (arg == "--chords") {
                chords_spec = next();
            } else if (arg == "--tempo") {
                tempo_bpm = std::stod(next());
            } else if (arg == "--out") {
                out_path = next();
            } else if (arg == "--volume") {
                volume_spec = next();
            } else {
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

    if (style_dir.empty() || chords_spec.empty()) {
        print_usage();
        return 1;
    }

    try {
        style_library::Style style = style_library::StyleLoader::load_from_directory(style_dir);
        std::vector<ChordStep> steps = parse_chord_sequence(chords_spec);

        pattern_sequencer::PatternSequencer sequencer(style);
        humanize_engine::HumanizeEngine humanizer;
        transport_fsm::TransportFSM transport(style);

        if (!volume_spec.empty()) apply_volume_spec(volume_spec, sequencer);

        const std::uint16_t ticks_per_quarter = 480;
        const double ticks_per_ms = (ticks_per_quarter * tempo_bpm) / 60000.0;

        style_library::MidiTrack output_track;
        std::uint32_t cumulative_ticks = 0;

        transport.request_start();

        for (const ChordStep& step : steps) {
            std::cout << step.chord.to_string() << " x" << step.cycles << " cycle(s)\n";
            for (int i = 0; i < step.cycles; ++i) {
                std::string pattern_id = transport.advance_to_next_pattern();
                if (pattern_id.empty()) break;

                const style_library::Pattern& pattern = style.pattern(pattern_id);
                auto rendered = sequencer.render(pattern_id, tempo_bpm, step.chord, true);
                auto humanized = humanizer.humanize(rendered, humanize_params_for_pattern(pattern));

                for (const auto& ev : humanized) {
                    std::uint32_t tick_on = cumulative_ticks +
                                             static_cast<std::uint32_t>(ev.start_ms * ticks_per_ms + 0.5);
                    std::uint32_t tick_off =
                        cumulative_ticks +
                        static_cast<std::uint32_t>((ev.start_ms + ev.duration_ms) * ticks_per_ms + 0.5);
                    output_track.notes.push_back(
                        {tick_on, tick_off, ev.channel, ev.note, ev.velocity});
                }

                cumulative_ticks += static_cast<std::uint32_t>(
                    pattern.length_ticks * static_cast<double>(ticks_per_quarter) /
                    pattern.ticks_per_quarter_note);
            }
        }

        transport.request_stop();
        std::string pattern_id;
        while (!(pattern_id = transport.advance_to_next_pattern()).empty()) {
            const style_library::Pattern& pattern = style.pattern(pattern_id);
            auto rendered = sequencer.render(pattern_id, tempo_bpm, steps.back().chord, true);
            auto humanized = humanizer.humanize(rendered, humanize_params_for_pattern(pattern));
            for (const auto& ev : humanized) {
                std::uint32_t tick_on =
                    cumulative_ticks + static_cast<std::uint32_t>(ev.start_ms * ticks_per_ms + 0.5);
                std::uint32_t tick_off =
                    cumulative_ticks +
                    static_cast<std::uint32_t>((ev.start_ms + ev.duration_ms) * ticks_per_ms + 0.5);
                output_track.notes.push_back({tick_on, tick_off, ev.channel, ev.note, ev.velocity});
            }
            cumulative_ticks += static_cast<std::uint32_t>(
                pattern.length_ticks * static_cast<double>(ticks_per_quarter) /
                pattern.ticks_per_quarter_note);
        }

        output_track.length_ticks = cumulative_ticks;

        style_library::MidiFile file;
        file.ticks_per_quarter_note = ticks_per_quarter;
        file.tracks.push_back(output_track);
        file.write(out_path);

        std::cout << "Écrit " << out_path << " (" << output_track.notes.size() << " notes, "
                  << cumulative_ticks << " ticks, tempo=" << tempo_bpm << " bpm)\n";
    } catch (const std::exception& e) {
        std::cerr << "Erreur: " << e.what() << "\n";
        return 1;
    }

    return 0;
}
