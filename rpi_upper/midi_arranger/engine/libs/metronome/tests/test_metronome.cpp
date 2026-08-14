#include <gtest/gtest.h>

#include "metronome/bar_timing.hpp"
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

TEST(Metronome, NotesDeClicPersonnalisables) {
    // Bug rapporté : volume du métronome insuffisant même vélocité et
    // Channel Volume au maximum -- les notes Claves/Hi Wood Block d'origine
    // sont des sons discrets dans la quasi-totalité des soundfonts GM. Les
    // notes doivent pouvoir être ajustées sans recompiler (voir
    // --metronome-accent-note/--metronome-regular-note dans main.cpp), le
    // rendu réel dépendant de la soundfont chargée sur le Pi cible.
    constexpr std::uint8_t kCustomAccent = 49;   // Crash Cymbal 1
    constexpr std::uint8_t kCustomRegular = 42;  // Closed Hi-Hat
    Metronome m(120.0, kCustomAccent, kCustomRegular);
    auto t0 = Clock::now();
    m.start(t0);

    auto first = m.tick(t0);
    ASSERT_EQ(first.size(), 1u);
    EXPECT_EQ(first[0].note, kCustomAccent);

    auto second = m.tick(t0 + std::chrono::milliseconds(500));
    ASSERT_EQ(second.size(), 2u);  // Note Off du precedent + Note On du nouveau
    EXPECT_EQ(second[1].note, kCustomRegular);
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

TEST(Metronome, BarReferenceTimeResteValideDurantLeDernierTempsDeLaMesure) {
    // Bug rapporté : la LED du dernier temps de la mesure (4e en 4/4, 3e en
    // 3/4) ne s'allumait jamais. Cause : bar_reference_time_ était mis à
    // jour DÈS que le clic du DERNIER temps sonnait (au moment où
    // current_beat_ venait d'être incrémenté et rebouclait à 0) -- pointant
    // ainsi prématurément vers le début de la mesure SUIVANTE, alors que
    // "now" n'avait pas encore atteint cet instant. current_beat_index()
    // (bar_timing.cpp), qui compare `now` à bar_reference_time() pour
    // calculer le temps à afficher, retombait alors immédiatement sur 0
    // pendant toute la durée du dernier temps.
    //
    // Ce test vérifie explicitement que bar_reference_time() reste ancré au
    // début de la mesure COURANTE (t0) pendant toute la fenêtre du dernier
    // temps [1500ms, 2000ms[, et ne bascule vers la mesure suivante qu'à
    // l'instant exact où celle-ci démarre réellement (t0+2000ms) -- pas
    // avant.
    Metronome m(120.0);  // 500ms/temps, 4/4 -> 2000ms/mesure
    auto t0 = Clock::now();
    m.start(t0);

    (void)m.tick(t0);                                       // temps 0
    (void)m.tick(t0 + std::chrono::milliseconds(500));       // temps 1
    (void)m.tick(t0 + std::chrono::milliseconds(1000));      // temps 2
    (void)m.tick(t0 + std::chrono::milliseconds(1500));      // temps 3 (dernier temps de la mesure)

    // On est maintenant DANS la fenêtre du dernier temps (avant que la
    // mesure suivante ne démarre à t0+2000ms) : la référence doit encore
    // pointer sur le début de la mesure COURANTE.
    EXPECT_EQ(m.bar_reference_time(), t0);
    EXPECT_EQ(current_beat_index(m.bar_reference_time(), m.tempo_bpm(), 4,
                                  t0 + std::chrono::milliseconds(1750)),
              3);

    (void)m.tick(t0 + std::chrono::milliseconds(2000));  // temps 0 de la mesure suivante
    EXPECT_EQ(m.bar_reference_time(), t0 + std::chrono::milliseconds(2000));
    EXPECT_EQ(current_beat_index(m.bar_reference_time(), m.tempo_bpm(), 4,
                                  t0 + std::chrono::milliseconds(2000)),
              0);
}
