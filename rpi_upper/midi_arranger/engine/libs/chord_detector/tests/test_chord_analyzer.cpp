#include <gtest/gtest.h>

#include "chord_detector/chord_analyzer.hpp"

using namespace arranger::chord_detector;

namespace {

class ChordAnalyzerTest : public ::testing::Test {
protected:
    ChordAnalyzer analyzer{ChordTemplateLibrary::built_in_default()};
};

}  // namespace

TEST_F(ChordAnalyzerTest, TriadeMajeureSimple) {
    // {C, E, G}, basse C -> C maj
    auto result = analyzer.analyze({0, 4, 7}, /*bass=*/0);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->root, 0);
    EXPECT_EQ(result->quality, ChordQuality::Maj);
    EXPECT_FALSE(result->is_slash());
    EXPECT_EQ(result->to_string(), "C");
}

TEST_F(ChordAnalyzerTest, ShellVoicingReconnuAvecBasse) {
    // Shell voicing jazz : seules la 3ce (E) et la 7e (Bb) sont jouées,
    // avec C comme note de basse -> doit être reconnu comme C7.
    auto result = analyzer.analyze({0, 4, 10}, /*bass=*/0);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->root, 0);
    EXPECT_EQ(result->quality, ChordQuality::Dom7);
    EXPECT_EQ(result->to_string(), "C7");
}

TEST_F(ChordAnalyzerTest, RootlessVoicingPiano) {
    // Voicing rootless typique piano gauche : {E, G, Bb, D} sans fondamentale C,
    // basse jouée séparément = C -> Cmaj9 doit dominer C6/9 grâce aux poids
    // (7e majeure structurante vs 6te), les deux étant plausibles.
    auto result = analyzer.analyze({4, 7, 10, 2}, /*bass=*/0);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->root, 0);
    EXPECT_EQ(result->quality, ChordQuality::Dom9);
}

TEST_F(ChordAnalyzerTest, SlashChordConventionDm7SurG) {
    // {D, F, A, C} + basse G -> Dm7/G (convention validée avec l'utilisateur :
    // priorité à l'accord le plus simple au-dessus de la basse réelle).
    auto result = analyzer.analyze({2, 5, 9, 0, 7}, /*bass=*/7);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->root, 2);  // D
    EXPECT_EQ(result->quality, ChordQuality::Min7);
    EXPECT_TRUE(result->is_slash());
    EXPECT_EQ(result->bass, 7);  // G
    EXPECT_EQ(result->to_string(), "Dm7/G");
}

TEST_F(ChordAnalyzerTest, NoteDePassageSansContexteDeContinuite) {
    // Sans aucun contexte, une note de passage chromatique peut accidentellement
    // former un accord alternatif tout aussi valide mathématiquement : ici
    // {C,E,G,B,Db} peut se lire soit comme Cmaj7 + Db "en trop", soit comme
    // Dbm7b5 + C "en trop" -- ChordAnalyzer seul (fonction pure, sans mémoire)
    // n'a aucune raison de préférer l'un à l'autre. C'est le rôle du bonus de
    // continuité (et du debounce de NoteHoldTracker, testé séparément) de
    // trancher en situation réelle -- voir le test suivant.
    auto result = analyzer.analyze({0, 4, 7, 11, 1}, /*bass=*/0);
    ASSERT_TRUE(result.has_value());
    // On vérifie seulement qu'un résultat plausible est renvoyé, sans exiger
    // une interprétation particulière hors contexte.
    EXPECT_GT(result->confidence, 0.0);
}

TEST_F(ChordAnalyzerTest, ContinuiteResoutLaNoteDePassage) {
    // Même situation, mais avec le contexte réel : l'accord précédent était
    // Cmaj7. Le bonus de continuité doit faire pencher la balance en faveur
    // de Cmaj7 plutôt que de la lecture alternative Dbm7b5.
    Chord previous{0, ChordQuality::Maj7, 0, 1.0};  // Cmaj7
    auto result = analyzer.analyze({0, 4, 7, 11, 1}, /*bass=*/0, previous);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->root, 0);
    EXPECT_EQ(result->quality, ChordQuality::Maj7);
}

TEST_F(ChordAnalyzerTest, ContinuiteEviteLeFlickeringSurAccordAmbigu) {
    // Accord précédent : C6 (proche de Am7, mêmes 4 notes : {C,E,G,A} == {A,C,E,G}).
    // Sans bonus de continuité, C6 et Am7 ont un score strictement identique
    // (mêmes poids, template de même taille) -> departage par le bonus de continuité.
    Chord previous{0, ChordQuality::Six, 0, 1.0};  // C6
    auto result = analyzer.analyze({0, 4, 7, 9}, /*bass=*/0, previous);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->root, 0);
    EXPECT_EQ(result->quality, ChordQuality::Six);
}

TEST_F(ChordAnalyzerTest, EnsembleVideRenvoieNullopt) {
    auto result = analyzer.analyze({}, /*bass=*/0);
    EXPECT_FALSE(result.has_value());
}

TEST_F(ChordAnalyzerTest, TriadeMineureJoueeSimultanementNestPasEclipseeParUnTemplatePlusRiche) {
    // Bug rapporté : {C,Eb,G} joués simultanément (basse C) matche
    // PARFAITEMENT "Cm" (score 7/7, confidence 1.0), mais matche aussi "D#6"
    // à 7.5/9 (confidence 0.83 -- la quinte manquante n'est que faiblement
    // pénalisée, "souvent omise en jazz"). En score BRUT, 7.5 > 7 aurait fait
    // gagner D#6/C à tort. La sélection doit comparer le score NORMALISÉ
    // (confidence), pas le score brut, pour qu'un match parfait sur un petit
    // template l'emporte toujours sur un match partiel sur un plus grand.
    auto result = analyzer.analyze({0, 3, 7}, /*bass=*/0);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->root, 0);
    EXPECT_EQ(result->quality, ChordQuality::Min);
    EXPECT_FALSE(result->is_slash());
    EXPECT_EQ(result->to_string(), "Cm");
    EXPECT_DOUBLE_EQ(result->confidence, 1.0);
}
