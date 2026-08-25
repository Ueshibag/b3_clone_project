#include <gtest/gtest.h>

#include "bb_bridge/bb_bridge_chord.hpp"

using namespace arranger;
using namespace arranger::chord_detector;

TEST(ChordToBbNotes, TriadeSimpleSansSeptieme) {
    voicing_engine::VoicingEngine engine;
    Chord c{0, ChordQuality::Maj, 0, 1.0};
    auto notes = bb_bridge::chord_to_bb_notes(c, engine);

    ASSERT_EQ(notes.size(), 3u);
    for (size_t i = 1; i < notes.size(); ++i) EXPECT_GT(notes[i], notes[i - 1]);
    EXPECT_EQ(notes[0] % 12, 0);  // racine Do
    EXPECT_EQ(notes[1] % 12, 4);  // tierce majeure
    EXPECT_EQ(notes[2] % 12, 7);  // quinte
}

TEST(ChordToBbNotes, AccordDeSeptiemeDeDominante) {
    voicing_engine::VoicingEngine engine;
    Chord c{0, ChordQuality::Dom7, 0, 1.0};
    auto notes = bb_bridge::chord_to_bb_notes(c, engine);

    ASSERT_EQ(notes.size(), 4u);
    EXPECT_EQ(notes[3] % 12, 10);  // septieme mineure reelle
}

TEST(ChordToBbNotes, MineurSeptiemeAvecTransposition) {
    voicing_engine::VoicingEngine engine;
    Chord c{2, ChordQuality::Min7, 2, 1.0};  // Re mineur 7
    auto notes = bb_bridge::chord_to_bb_notes(c, engine);

    ASSERT_EQ(notes.size(), 4u);
    EXPECT_EQ(notes[0] % 12, 2);  // racine Re
    EXPECT_EQ(notes[1] % 12, 5);  // tierce mineure (Fa)
    EXPECT_EQ(notes[2] % 12, 9);  // quinte (La)
    EXPECT_EQ(notes[3] % 12, 0);  // septieme mineure (Do)
}

TEST(ChordToBbNotes, Sus4SubstitutionTierceParQuarte) {
    voicing_engine::VoicingEngine engine;
    Chord c{7, ChordQuality::Sus4, 7, 1.0};  // Sol sus4
    auto notes = bb_bridge::chord_to_bb_notes(c, engine);

    ASSERT_EQ(notes.size(), 3u);  // pas de vraie 7e dans le gabarit brut
    EXPECT_EQ(notes[0] % 12, 7);  // racine Sol
    EXPECT_EQ(notes[1] % 12, 0);  // "tierce" = quarte suspendue
    EXPECT_EQ(notes[2] % 12, 2);  // quinte
}

TEST(ChordToBbNotes, Dom7Sus4AVraieSeptieme) {
    voicing_engine::VoicingEngine engine;
    Chord c{7, ChordQuality::Dom7Sus4, 7, 1.0};  // Sol 7sus4 -- vraie 7e cette fois
    auto notes = bb_bridge::chord_to_bb_notes(c, engine);

    ASSERT_EQ(notes.size(), 4u);
    EXPECT_EQ(notes[3] % 12, 5);  // septieme mineure reelle (7+10=17%12=5)
}

TEST(ChordToBbNotes, PlacementAutourDuRegistreDeBase) {
    voicing_engine::VoicingEngine engine;
    Chord c{0, ChordQuality::Maj, 0, 1.0};
    auto notes = bb_bridge::chord_to_bb_notes(c, engine, /*base_note=*/60);

    ASSERT_FALSE(notes.empty());
    EXPECT_LE(std::abs(static_cast<int>(notes[0]) - 60), 6);
}
