// Outil CLI : chord_detector_replay
//
// Valide le détecteur d'accords (ChordAnalyzer, exactement le même code que
// celui utilisé par arranger_engine en production -- pas de réimplémentation
// séparée) contre un corpus de cas de test texte, sans matériel MIDI ni
// interface graphique. Beaucoup plus rapide et systématique que de rejouer
// chaque accord à la main sur un clavier (physique ou virtuel type VMPK).
//
// Format du fichier de corpus (un accord "en bloc" par ligne) :
//
//   <nom_attendu>  <note_midi_1> <note_midi_2> [note_midi_3 ...]
//
//   - <nom_attendu> : le nom que Chord::to_string() doit produire, dans la
//     même notation que l'affichage réel du dashboard (ex. "Cm", "Fmaj7",
//     "G7", "Dm7/G" pour un accord slash).
//   - Les notes suivantes sont des numéros MIDI (0-127), équivalents à une
//     série de messages Note On simultanés (accord "en bloc", plaqué) --
//     c'est suffisant pour valider ChordAnalyzer, qui ne raisonne que sur
//     l'ensemble des classes de hauteur actives une fois stabilisé, pas sur
//     le timing d'attaque (voir NoteHoldTracker pour la partie temporelle,
//     testée séparément dans test_note_hold_tracker.cpp).
//   - La note la plus grave de la ligne détermine la basse, exactement comme
//     au clavier réel (voir note_hold_tracker.cpp : basse = note MIDI la
//     plus basse parmi les notes actives).
//   - Lignes vides et lignes commençant par '#' ignorées (commentaires).
//
// Exemple :
//   # Triades de base
//   Cm        60 63 67
//   Fmaj7     53 57 60 64
//   # Slash chord
//   Dm7/G     43 50 53 57 60
//
// Sortie : tableau attendu/obtenu par ligne, résumé final, code de sortie 0
// si tout passe, 1 sinon (utilisable dans un script ou un hook CI).
//
// Usage : chord_detector_replay <fichier_corpus.txt>

#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "chord_detector/chord_analyzer.hpp"

using arranger::chord_detector::ChordAnalyzer;
using arranger::chord_detector::ChordTemplateLibrary;

namespace {

struct TestCase {
    std::string expected;
    std::vector<int> midi_notes;
    int line_number;
};

std::vector<std::string> tokenize(const std::string& line) {
    std::istringstream iss(line);
    std::vector<std::string> tokens;
    std::string tok;
    while (iss >> tok) tokens.push_back(tok);
    return tokens;
}

std::vector<TestCase> parse_corpus(const std::string& path) {
    std::ifstream file(path);
    if (!file) {
        throw std::runtime_error("Impossible d'ouvrir le fichier de corpus: " + path);
    }

    std::vector<TestCase> cases;
    std::string line;
    int line_number = 0;

    while (std::getline(file, line)) {
        ++line_number;
        auto tokens = tokenize(line);
        if (tokens.empty() || tokens.front().starts_with('#')) continue;

        if (tokens.size() < 2) {
            throw std::runtime_error("Ligne " + std::to_string(line_number) +
                                      ": attendu '<nom_accord> <note1> [note2 ...]', trouvé: " + line);
        }

        TestCase tc;
        tc.expected = tokens.front();
        tc.line_number = line_number;
        for (std::size_t i = 1; i < tokens.size(); ++i) {
            try {
                int note = std::stoi(tokens[i]);
                if (note < 0 || note > 127) {
                    throw std::runtime_error("Ligne " + std::to_string(line_number) +
                                              ": note MIDI hors plage (0-127): " + tokens[i]);
                }
                tc.midi_notes.push_back(note);
            } catch (const std::invalid_argument&) {
                throw std::runtime_error("Ligne " + std::to_string(line_number) +
                                          ": note MIDI invalide: " + tokens[i]);
            }
        }
        cases.push_back(std::move(tc));
    }

    return cases;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "Usage: chord_detector_replay <fichier_corpus.txt>\n";
        return 2;
    }

    std::vector<TestCase> cases;
    try {
        cases = parse_corpus(argv[1]);
    } catch (const std::exception& e) {
        std::cerr << "Erreur: " << e.what() << "\n";
        return 2;
    }

    if (cases.empty()) {
        std::cerr << "Erreur: aucun cas de test dans " << argv[1] << "\n";
        return 2;
    }

    // Mêmes templates que ceux utilisés par arranger_engine en production
    // (voir app/src/main.cpp) -- garantit que ce test reflète fidèlement le
    // comportement réel, pas une logique parallèle qui pourrait diverger.
    ChordAnalyzer analyzer(ChordTemplateLibrary::built_in_default());

    int passed = 0;
    int failed = 0;

    const int col_line = 7, col_expected = 14, col_obtained = 14, col_conf = 8;
    std::cout << std::left << std::setw(col_line) << "Ligne" << std::setw(col_expected) << "Attendu"
              << std::setw(col_obtained) << "Obtenu" << std::setw(col_conf) << "Conf." << "Statut\n";
    std::cout << std::string(col_line + col_expected + col_obtained + col_conf + 6, '-') << "\n";

    for (const auto& tc : cases) {
        std::set<std::uint8_t> pitch_classes;
        std::uint8_t bass_pitch_class = 0;
        int lowest_note = 128;
        for (int note : tc.midi_notes) {
            pitch_classes.insert(static_cast<std::uint8_t>(note % 12));
            if (note < lowest_note) {
                lowest_note = note;
                bass_pitch_class = static_cast<std::uint8_t>(note % 12);
            }
        }

        std::optional<arranger::chord_detector::Chord> result =
            analyzer.analyze(pitch_classes, bass_pitch_class);

        std::string obtained = result.has_value() ? result->to_string() : "(aucun)";
        double confidence = result.has_value() ? result->confidence : 0.0;
        bool ok = (obtained == tc.expected);

        if (ok) {
            ++passed;
        } else {
            ++failed;
        }

        std::cout << std::left << std::setw(col_line) << tc.line_number << std::setw(col_expected)
                  << tc.expected << std::setw(col_obtained) << obtained << std::setw(col_conf)
                  << std::fixed << std::setprecision(2) << confidence << (ok ? "OK" : "FAIL") << "\n";
    }

    std::cout << std::string(col_line + col_expected + col_obtained + col_conf + 6, '-') << "\n";
    std::cout << passed << "/" << cases.size() << " réussis";
    if (failed > 0) std::cout << " (" << failed << " échec(s))";
    std::cout << "\n";

    return failed == 0 ? 0 : 1;
}
