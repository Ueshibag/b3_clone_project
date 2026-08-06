#include <gtest/gtest.h>

#include <filesystem>

#include "style_library/midi_file.hpp"

using namespace arranger::style_library;
namespace fs = std::filesystem;

namespace {

fs::path temp_path(const std::string& name) {
    return fs::temp_directory_path() / ("midi_arranger_test_" + name);
}

}  // namespace

TEST(MidiFile, AllerRetourNotesSimples) {
    MidiFile file;
    file.ticks_per_quarter_note = 480;
    MidiTrack track;
    track.notes.push_back({0, 240, 0, 60, 100});     // C4, demi-noire, canal 0
    track.notes.push_back({240, 480, 0, 64, 90});    // E4
    track.notes.push_back({480, 960, 0, 67, 80});    // G4, noire
    file.tracks.push_back(track);

    const auto path = temp_path("roundtrip.mid");
    file.write(path.string());

    MidiFile reloaded = MidiFile::read(path.string());
    fs::remove(path);

    EXPECT_EQ(reloaded.ticks_per_quarter_note, 480);
    ASSERT_EQ(reloaded.tracks.size(), 1u);
    ASSERT_EQ(reloaded.tracks[0].notes.size(), 3u);

    EXPECT_EQ(reloaded.tracks[0].notes[0].note, 60);
    EXPECT_EQ(reloaded.tracks[0].notes[0].tick_on, 0u);
    EXPECT_EQ(reloaded.tracks[0].notes[0].tick_off, 240u);
    EXPECT_EQ(reloaded.tracks[0].notes[0].velocity, 100);

    EXPECT_EQ(reloaded.tracks[0].notes[2].note, 67);
    EXPECT_EQ(reloaded.tracks[0].notes[2].duration_ticks(), 480u);
}

TEST(MidiFile, PlusieursPistesEtCanaux) {
    MidiFile file;
    file.ticks_per_quarter_note = 480;

    MidiTrack drums;
    drums.notes.push_back({0, 60, 9, 36, 110});  // grosse caisse, canal 9 (10 en 1-indexé)
    MidiTrack bass;
    bass.notes.push_back({0, 480, 1, 36, 100});  // basse, canal 1

    file.tracks = {drums, bass};

    const auto path = temp_path("multitrack.mid");
    file.write(path.string());
    MidiFile reloaded = MidiFile::read(path.string());
    fs::remove(path);

    ASSERT_EQ(reloaded.tracks.size(), 2u);
    EXPECT_EQ(reloaded.tracks[0].notes[0].channel, 9);
    EXPECT_EQ(reloaded.tracks[1].notes[0].channel, 1);
}

TEST(MidiFile, NotesChevauchantesMemeCanalNotesDifferentes) {
    // Deux notes différentes qui se chevauchent dans le temps (accord tenu) :
    // aucune ambiguïté attendue puisqu'elles ont des numéros de note distincts.
    MidiFile file;
    MidiTrack track;
    track.notes.push_back({0, 960, 0, 60, 100});  // C tenue longtemps
    track.notes.push_back({240, 720, 0, 64, 90});  // E qui commence et finit pendant que C sonne
    file.tracks.push_back(track);

    const auto path = temp_path("overlap.mid");
    file.write(path.string());
    MidiFile reloaded = MidiFile::read(path.string());
    fs::remove(path);

    ASSERT_EQ(reloaded.tracks[0].notes.size(), 2u);
    EXPECT_EQ(reloaded.tracks[0].notes[0].tick_off, 960u);
    EXPECT_EQ(reloaded.tracks[0].notes[1].tick_on, 240u);
    EXPECT_EQ(reloaded.tracks[0].notes[1].tick_off, 720u);
}

TEST(MidiFile, FichierInexistantLeveUneException) {
    EXPECT_THROW(MidiFile::read("/chemin/qui/n_existe/vraiment/pas.mid"), std::runtime_error);
}

TEST(MidiFile, SilenceDeFinDePistePreserve) {
    // Une piste dont la dernière note s'arrête à 480 ticks, mais dont la
    // longueur réelle (length_ticks) est 1920 -- un silence de fin
    // intentionnel (ex. pour caler exactement sur une mesure) doit survivre
    // à l'aller-retour, pas être tronqué au tick de la dernière note.
    MidiFile file;
    file.ticks_per_quarter_note = 480;
    MidiTrack track;
    track.notes.push_back({0, 480, 0, 60, 100});
    track.length_ticks = 1920;
    file.tracks.push_back(track);

    const auto path = temp_path("trailing_silence.mid");
    file.write(path.string());
    MidiFile reloaded = MidiFile::read(path.string());
    fs::remove(path);

    ASSERT_EQ(reloaded.tracks.size(), 1u);
    EXPECT_EQ(reloaded.tracks[0].length_ticks, 1920u);
}
