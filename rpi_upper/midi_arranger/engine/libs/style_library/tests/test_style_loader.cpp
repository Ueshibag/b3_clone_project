#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

#include "style_library/midi_file.hpp"
#include "style_library/style_loader.hpp"

using namespace arranger::style_library;
namespace fs = std::filesystem;

namespace {

// Construit un dossier de style minimal et cohérent, réutilisé par plusieurs
// tests, avec la possibilité de "casser" un aspect précis pour tester la
// détection d'erreurs (fichier manquant, JSON invalide...).
class StyleLoaderTest : public ::testing::Test {
protected:
    fs::path dir = fs::temp_directory_path() / "midi_arranger_test_style_fixture";

    void SetUp() override {
        fs::remove_all(dir);
        fs::create_directories(dir / "patterns");
        write_style_json();
        write_pattern_files();
    }

    void TearDown() override { fs::remove_all(dir); }

    void write_style_json() {
        std::ofstream out(dir / "style.json");
        out << R"({
          "id": "test_style",
          "name": "Test Style",
          "family": "Test Family",
          "genre": "jazz",
          "time_signature": "4/4",
          "tempo_range": { "min": 100, "max": 180, "default": 132 },
          "swing_ratio": 0.6,
          "sections": {
            "main": ["main_a"]
          },
          "instruments": {
            "drums": { "channel": 9, "program": null, "soundfont_preset": "jazz_kit" },
            "bass":  { "channel": 1, "program": 33 }
          }
        })";
    }

    // Fabrique un fichier .mid minimal : batterie (canal 9) + basse (canal 1).
    void write_pattern_midi(const std::string& pattern_id) {
        MidiFile file;
        file.ticks_per_quarter_note = 480;

        MidiTrack drums;
        drums.notes.push_back({0, 60, 9, 36, 110});    // grosse caisse
        drums.notes.push_back({240, 300, 9, 42, 70});  // charleston

        MidiTrack bass;
        bass.notes.push_back({0, 480, 1, 36, 100});  // fondamentale (C2), rôle "root"
        bass.notes.push_back({480, 960, 1, 43, 90}); // G2, rôle "fifth"
        bass.length_ticks = 1920;  // silence de fin intentionnel (calage sur 2 mesures)

        file.tracks = {drums, bass};
        file.write((dir / "patterns" / (pattern_id + ".mid")).string());
    }

    void write_pattern_roles(const std::string& pattern_id) {
        std::ofstream out(dir / "patterns" / (pattern_id + ".roles.json"));
        out << R"({
          "reference_chord": "Cmaj7",
          "tracks": {
            "drums": {
              "mode": "absolute",
              "humanize": { "timing_jitter_ms": [-6, 6], "velocity_jitter": [-12, 8],
                             "ghost_snare_probability": 0.2 }
            },
            "bass": {
              "mode": "chord_relative",
              "default_role": "root",
              "note_roles": { "36": "root", "43": "fifth" },
              "humanize": { "timing_jitter_ms": [-12, 8], "velocity_jitter": [-10, 6] }
            }
          }
        })";
    }

    void write_pattern_files(const std::string& pattern_id = "main_a") {
        write_pattern_midi(pattern_id);
        write_pattern_roles(pattern_id);
    }
};

}  // namespace

TEST_F(StyleLoaderTest, ChargeUnStyleCompletCorrectement) {
    Style style = StyleLoader::load_from_directory(dir.string());

    EXPECT_EQ(style.id, "test_style");
    EXPECT_EQ(style.family, "Test Family");
    EXPECT_EQ(style.tempo_range.default_bpm, 132);
    EXPECT_DOUBLE_EQ(style.swing_ratio, 0.6);
    ASSERT_TRUE(style.instruments.count("bass"));
    EXPECT_EQ(style.instruments.at("bass").channel, 1);
    EXPECT_EQ(style.instruments.at("bass").program, 33);
    EXPECT_FALSE(style.instruments.at("drums").program.has_value());

    ASSERT_TRUE(style.sections.count("main"));
    ASSERT_EQ(style.sections.at("main").size(), 1u);
    EXPECT_EQ(style.sections.at("main")[0], "main_a");

    ASSERT_TRUE(style.patterns.count("main_a"));
    const Pattern& pattern = style.pattern("main_a");
    EXPECT_EQ(pattern.reference_chord, "Cmaj7");
    EXPECT_EQ(pattern.length_ticks, 1920u);
    ASSERT_EQ(pattern.tracks.size(), 2u);

    // Les notes ont été correctement réparties par canal MIDI, pas par ordre
    // de piste dans le fichier.
    const PatternTrack* bass_track = nullptr;
    const PatternTrack* drums_track = nullptr;
    for (const auto& t : pattern.tracks) {
        if (t.instrument_name == "bass") bass_track = &t;
        if (t.instrument_name == "drums") drums_track = &t;
    }
    ASSERT_NE(bass_track, nullptr);
    ASSERT_NE(drums_track, nullptr);

    ASSERT_EQ(bass_track->midi.notes.size(), 2u);
    EXPECT_EQ(bass_track->midi.notes[0].note, 36);
    EXPECT_EQ(bass_track->roles.mode, TrackMode::ChordRelative);
    EXPECT_EQ(bass_track->roles.note_roles.at(36), HarmonicRole::Root);
    EXPECT_EQ(bass_track->roles.note_roles.at(43), HarmonicRole::Fifth);
    EXPECT_DOUBLE_EQ(bass_track->roles.humanize.timing_jitter_ms_min, -12.0);

    ASSERT_EQ(drums_track->midi.notes.size(), 2u);
    EXPECT_EQ(drums_track->roles.mode, TrackMode::Absolute);
    ASSERT_TRUE(drums_track->roles.humanize.extra.count("ghost_snare_probability"));
    EXPECT_DOUBLE_EQ(drums_track->roles.humanize.extra.at("ghost_snare_probability")[0], 0.2);
}

TEST_F(StyleLoaderTest, FamilleAbsenteDonneChaineVideRetrocompatibilite) {
    std::ofstream out(dir / "style.json");
    out << R"({
      "id": "test_style",
      "name": "Test Style",
      "genre": "jazz",
      "time_signature": "4/4",
      "tempo_range": { "min": 100, "max": 180, "default": 132 },
      "sections": { "main": ["main_a"] },
      "instruments": {
        "drums": { "channel": 9, "program": null },
        "bass":  { "channel": 1, "program": 33 }
      }
    })";
    out.close();
    Style style = StyleLoader::load_from_directory(dir.string());
    EXPECT_EQ(style.family, "");
}

TEST_F(StyleLoaderTest, StyleJsonManquantLeveUneException) {
    fs::remove(dir / "style.json");
    EXPECT_THROW(StyleLoader::load_from_directory(dir.string()), std::runtime_error);
}

TEST_F(StyleLoaderTest, PatternMidiManquantLeveUneException) {
    fs::remove(dir / "patterns" / "main_a.mid");
    EXPECT_THROW(StyleLoader::load_from_directory(dir.string()), std::runtime_error);
}

TEST_F(StyleLoaderTest, StyleJsonInvalideLeveUneException) {
    std::ofstream out(dir / "style.json");
    out << "{ ceci n'est pas du JSON valide";
    out.close();
    EXPECT_THROW(StyleLoader::load_from_directory(dir.string()), std::runtime_error);
}

TEST_F(StyleLoaderTest, InstrumentInconnuDansRolesLeveUneException) {
    std::ofstream out(dir / "patterns" / "main_a.roles.json");
    out << R"({
      "reference_chord": "Cmaj7",
      "tracks": {
        "guitar": { "mode": "chord_relative_voicing", "voicing_style": "drop2" }
      }
    })";
    out.close();
    // "guitar" n'existe pas dans style.json (instruments) -> doit être détecté.
    EXPECT_THROW(StyleLoader::load_from_directory(dir.string()), std::runtime_error);
}

TEST_F(StyleLoaderTest, ModeInconnuLeveUneException) {
    std::ofstream out(dir / "patterns" / "main_a.roles.json");
    out << R"({
      "reference_chord": "Cmaj7",
      "tracks": {
        "bass": { "mode": "ceci_nexiste_pas" }
      }
    })";
    out.close();
    EXPECT_THROW(StyleLoader::load_from_directory(dir.string()), std::runtime_error);
}
