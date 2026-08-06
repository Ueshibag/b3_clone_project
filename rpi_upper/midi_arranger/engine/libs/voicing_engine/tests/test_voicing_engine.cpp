#include <gtest/gtest.h>

#include "voicing_engine/voicing_engine.hpp"

using namespace arranger::voicing_engine;
using arranger::chord_detector::Chord;
using arranger::chord_detector::ChordQuality;
using arranger::style_library::HarmonicRole;

// --- pitch_class_from_note_name -------------------------------------------

TEST(PitchClassFromNoteName, NotesSimples) {
    EXPECT_EQ(pitch_class_from_note_name("C"), 0);
    EXPECT_EQ(pitch_class_from_note_name("D"), 2);
    EXPECT_EQ(pitch_class_from_note_name("G"), 7);
    EXPECT_EQ(pitch_class_from_note_name("B"), 11);
}

TEST(PitchClassFromNoteName, DiesesEtBemols) {
    EXPECT_EQ(pitch_class_from_note_name("C#"), 1);
    EXPECT_EQ(pitch_class_from_note_name("Db"), 1);
    EXPECT_EQ(pitch_class_from_note_name("F#"), 6);
    EXPECT_EQ(pitch_class_from_note_name("Bb"), 10);
}

TEST(PitchClassFromNoteName, IgnoreLaQualiteDeLAccord) {
    EXPECT_EQ(pitch_class_from_note_name("Cmaj7"), 0);
    EXPECT_EQ(pitch_class_from_note_name("Ebm7"), 3);
    EXPECT_EQ(pitch_class_from_note_name("F#7"), 6);
}

// --- VoicingEngine::interval_for_role -------------------------------------

namespace {
class VoicingEngineTest : public ::testing::Test {
protected:
    VoicingEngine engine;
};
}  // namespace

TEST_F(VoicingEngineTest, IntervalesStandardsPresentsDansLeTemplate) {
    EXPECT_EQ(engine.interval_for_role(ChordQuality::Dom7, HarmonicRole::Seventh), 10);
    EXPECT_EQ(engine.interval_for_role(ChordQuality::Maj7, HarmonicRole::Seventh), 11);
    EXPECT_EQ(engine.interval_for_role(ChordQuality::Min7, HarmonicRole::Third), 3);
    EXPECT_EQ(engine.interval_for_role(ChordQuality::Dom7, HarmonicRole::Fifth), 7);
}

TEST_F(VoicingEngineTest, SixteReconnueCommeSeptiemePourAccordSix) {
    // Un accord "six" n'a pas de 7e à proprement parler ; demander le rôle
    // Seventh renvoie la sixte (intervalle 9), qui en est l'équivalent de
    // couleur le plus haut.
    EXPECT_EQ(engine.interval_for_role(ChordQuality::Six, HarmonicRole::Seventh), 9);
}

TEST_F(VoicingEngineTest, ReplisPourRolesAbsentsDuTemplate) {
    // Sus4 n'a pas de tierce : repli sur la quarte suspendue (intervalle 5).
    EXPECT_EQ(engine.interval_for_role(ChordQuality::Sus4, HarmonicRole::Third), 5);
    // Neuvième naturelle générique quand absente du template (ex. Maj7 simple).
    EXPECT_EQ(engine.interval_for_role(ChordQuality::Maj7, HarmonicRole::Ninth), 14);
}

TEST_F(VoicingEngineTest, ChromaticApproachLeveUneException) {
    EXPECT_THROW((void)engine.interval_for_role(ChordQuality::Dom7, HarmonicRole::ChromaticApproach),
                 std::invalid_argument);
}

TEST_F(VoicingEngineTest, ChordToneNearestLeveUneExceptionSurCetteSurcharge) {
    EXPECT_THROW((void)engine.interval_for_role(ChordQuality::Dom7, HarmonicRole::ChordToneNearest),
                 std::invalid_argument);
}

// --- transpose_chord_relative_note (basse) --------------------------------

TEST(TransposeChordRelativeNote, PreserveLeRegistreDOctaveEtChangeDeFondamentale) {
    // Note écrite : C2 (36), rôle Root, référence C. Accord cible : Dm7 (root=D=2).
    Chord target{2, ChordQuality::Min7, 2, 1.0};
    std::uint8_t result = transpose_chord_relative_note(36, HarmonicRole::Root, /*ref_root=*/0, target);
    EXPECT_EQ(result, 38);  // D2
}

TEST(TransposeChordRelativeNote, RoleQuinteSurAccordCible) {
    // Note écrite : G2 (43), rôle Fifth, référence C. Accord cible : G7 (root=G=7).
    Chord target{7, ChordQuality::Dom7, 7, 1.0};
    std::uint8_t result = transpose_chord_relative_note(43, HarmonicRole::Fifth, /*ref_root=*/0, target);
    // Quinte de G7 = D, dans le même registre que la note écrite (D3=50).
    EXPECT_EQ(result, 50);
}

TEST(TransposeChordRelativeNote, ChordToneNearestChercheLaNoteLaPlusProche) {
    // Note écrite proche de Db4 (61), accord cible Cmaj7 (root=C=0). La note
    // de l'accord la plus proche de 61 doit être E4 (64, tierce) ou C4 (60,
    // fondamentale) -- ici C4 (distance 1) doit gagner sur E4 (distance 3).
    Chord target{0, ChordQuality::Maj7, 0, 1.0};
    std::uint8_t result =
        transpose_chord_relative_note(61, HarmonicRole::ChordToneNearest, /*ref_root=*/0, target);
    EXPECT_EQ(result, 60);
}

TEST(TransposeChordRelativeNote, ChromaticApproachLeveUneException) {
    Chord target{0, ChordQuality::Maj7, 0, 1.0};
    EXPECT_THROW((void)transpose_chord_relative_note(60, HarmonicRole::ChromaticApproach, 0, target),
                 std::invalid_argument);
}

// --- VoicingEngine::compute_voicing ----------------------------------------

TEST_F(VoicingEngineTest, ShellVoicingCmaj7) {
    Chord cmaj7{0, ChordQuality::Maj7, 0, 1.0};
    auto voicing = engine.compute_voicing("shell_3_7", cmaj7);
    ASSERT_EQ(voicing.size(), 2u);
    // Tierce (E) puis septième (B), en position ascendante resserrée autour
    // du do central.
    EXPECT_EQ(voicing[0] % 12, 4);   // E
    EXPECT_EQ(voicing[1] % 12, 11);  // B
    EXPECT_LT(voicing[0], voicing[1]);
}

TEST_F(VoicingEngineTest, Drop2Cmaj7FormeClassique) {
    Chord cmaj7{0, ChordQuality::Maj7, 0, 1.0};
    auto voicing = engine.compute_voicing("drop2", cmaj7);
    ASSERT_EQ(voicing.size(), 4u);
    // Forme classique drop2 de Cmaj7 : G3(55), C4(60), E4(64), B4(71).
    EXPECT_EQ(voicing[0], 55);
    EXPECT_EQ(voicing[1], 60);
    EXPECT_EQ(voicing[2], 64);
    EXPECT_EQ(voicing[3], 71);
}

TEST_F(VoicingEngineTest, ConduiteDesVoixMouvementMinimalEntreDeuxAccords) {
    // Shell voicing (tierce+septième) de Cmaj7, puis transition vers Dm7 :
    // les guide tones E-B doivent glisser d'un demi-ton chacun vers F-C
    // (mouvement classique de guide-tone line), pas sauter d'occtave.
    Chord cmaj7{0, ChordQuality::Maj7, 0, 1.0};
    Chord dm7{2, ChordQuality::Min7, 2, 1.0};

    auto first = engine.compute_voicing("shell_3_7", cmaj7);
    auto second = engine.compute_voicing("shell_3_7", dm7, first);

    ASSERT_EQ(second.size(), 2u);
    EXPECT_EQ(std::abs(static_cast<int>(second[0]) - static_cast<int>(first[0])), 1);
    EXPECT_EQ(std::abs(static_cast<int>(second[1]) - static_cast<int>(first[1])), 1);
}

TEST_F(VoicingEngineTest, StyleDeVoicingInconnuLeveUneException) {
    Chord cmaj7{0, ChordQuality::Maj7, 0, 1.0};
    EXPECT_THROW(engine.compute_voicing("style_qui_nexiste_pas", cmaj7), std::invalid_argument);
}
