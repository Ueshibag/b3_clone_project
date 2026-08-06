#include <gtest/gtest.h>

#include "metronome/metronome.hpp"

using namespace arranger::metronome;
using Clock = std::chrono::steady_clock;

TEST(Metronome, TempoParDefautEst60) {
    Metronome m;
    EXPECT_DOUBLE_EQ(m.tempo_bpm(), 60.0);
}

TEST(Metronome, SetTempoClampeAuxBornes) {
    Metronome m;
    m.set_tempo_bpm(5.0);
    EXPECT_DOUBLE_EQ(m.tempo_bpm(), 10.0);
    m.set_tempo_bpm(500.0);
    EXPECT_DOUBLE_EQ(m.tempo_bpm(), 160.0);
    m.set_tempo_bpm(100.0);
    EXPECT_DOUBLE_EQ(m.tempo_bpm(), 100.0);
}

TEST(Metronome, ConstructeurClampeAussi) {
    Metronome m(1000.0);
    EXPECT_DOUBLE_EQ(m.tempo_bpm(), 160.0);
}

TEST(Metronome, RienAvantLeDemarrage) {
    Metronome m;
    EXPECT_FALSE(m.is_running());
    EXPECT_TRUE(m.tick(Clock::now()).empty());
}

TEST(Metronome, PremierClicEstAccentueEtPartAuBonInstant) {
    Metronome m(120.0);  // 500ms/temps
    auto t0 = Clock::now();
    m.start(t0);

    auto events = m.tick(t0);
    ASSERT_EQ(events.size(), 1u);
    EXPECT_EQ(events[0].note, Metronome::kAccentNote);
    EXPECT_TRUE(events[0].is_note_on);
}

TEST(Metronome, SequencePatternEnQuatreQuatre) {
    // 120 bpm, 4/4 -> clics a t0, t0+500, t0+1000, t0+1500, t0+2000 (accent), ...
    Metronome m(120.0);
    auto t0 = Clock::now();
    m.start(t0);

    std::vector<std::uint8_t> notes_recus;
    for (int i = 0; i < 5; ++i) {
        auto now = t0 + std::chrono::milliseconds(500 * i);
        for (auto& ev : m.tick(now)) {
            if (ev.is_note_on) notes_recus.push_back(ev.note);
        }
    }

    ASSERT_EQ(notes_recus.size(), 5u);
    EXPECT_EQ(notes_recus[0], Metronome::kAccentNote);   // temps 1
    EXPECT_EQ(notes_recus[1], Metronome::kRegularNote);  // temps 2
    EXPECT_EQ(notes_recus[2], Metronome::kRegularNote);  // temps 3
    EXPECT_EQ(notes_recus[3], Metronome::kRegularNote);  // temps 4
    EXPECT_EQ(notes_recus[4], Metronome::kAccentNote);   // temps 1 de la mesure suivante
}

TEST(Metronome, SequencePatternEnTroisQuatre) {
    Metronome m(120.0);
    m.set_meter(Meter::ThreeFour);
    auto t0 = Clock::now();
    m.start(t0);

    std::vector<std::uint8_t> notes_recus;
    for (int i = 0; i < 4; ++i) {
        auto now = t0 + std::chrono::milliseconds(500 * i);
        for (auto& ev : m.tick(now)) {
            if (ev.is_note_on) notes_recus.push_back(ev.note);
        }
    }

    ASSERT_EQ(notes_recus.size(), 4u);
    EXPECT_EQ(notes_recus[0], Metronome::kAccentNote);   // temps 1
    EXPECT_EQ(notes_recus[1], Metronome::kRegularNote);  // temps 2
    EXPECT_EQ(notes_recus[2], Metronome::kRegularNote);  // temps 3
    EXPECT_EQ(notes_recus[3], Metronome::kAccentNote);   // temps 1 de la mesure suivante
}

TEST(Metronome, ChaqueClicEnvoieLeNoteOffDuPrecedent) {
    Metronome m(120.0);
    auto t0 = Clock::now();
    m.start(t0);

    (void)m.tick(t0);  // 1er clic, pas de note off avant (rien d'actif)
    auto second = m.tick(t0 + std::chrono::milliseconds(500));

    ASSERT_EQ(second.size(), 2u);
    EXPECT_FALSE(second[0].is_note_on);           // note off du 1er clic
    EXPECT_EQ(second[0].note, Metronome::kAccentNote);
    EXPECT_TRUE(second[1].is_note_on);            // note on du 2e clic
    EXPECT_EQ(second[1].note, Metronome::kRegularNote);
}

TEST(Metronome, StopRenvoieLeNoteOffDuClicActif) {
    Metronome m(120.0);
    auto t0 = Clock::now();
    m.start(t0);
    (void)m.tick(t0);  // clic actif en cours

    auto note_off = m.stop();
    ASSERT_TRUE(note_off.has_value());
    EXPECT_FALSE(note_off->is_note_on);
    EXPECT_EQ(note_off->note, Metronome::kAccentNote);
    EXPECT_FALSE(m.is_running());
}

TEST(Metronome, StopSansClicActifNeRenvoieRien) {
    Metronome m(120.0);
    EXPECT_FALSE(m.stop().has_value());
}

TEST(Metronome, RienApresLArret) {
    Metronome m(120.0);
    auto t0 = Clock::now();
    m.start(t0);
    (void)m.tick(t0);
    (void)m.stop();

    EXPECT_TRUE(m.tick(t0 + std::chrono::milliseconds(500)).empty());
}

TEST(Metronome, BarReferenceTimeSuitLeDebutDeChaqueMesure) {
    Metronome m(120.0);  // 500ms/temps, 4/4 -> 2000ms/mesure
    auto t0 = Clock::now();
    m.start(t0);
    EXPECT_EQ(m.bar_reference_time(), t0);

    // Avance jusqu'a la 2e mesure (temps 1 a t0+2000ms).
    for (int i = 0; i < 5; ++i) (void)m.tick(t0 + std::chrono::milliseconds(500 * i));

    EXPECT_EQ(m.bar_reference_time(), t0 + std::chrono::milliseconds(2000));
}
