#include <gtest/gtest.h>

#include "chord_detector/dual_keyboard.hpp"

using namespace arranger::chord_detector;

namespace {
Chord make_chord(std::uint8_t root, double confidence) {
    return Chord{root, ChordQuality::Maj, root, confidence};
}
}  // namespace

TEST(ReconcileChord, RienDesDeuxCotesRenvoieRienNonTenu) {
    auto result = reconcile_chord(std::nullopt, false, std::nullopt, false);
    EXPECT_FALSE(result.chord.has_value());
    EXPECT_FALSE(result.held);
}

TEST(ReconcileChord, SeulLowerConfiantEtTenu) {
    auto lower = make_chord(0, 1.0);  // C, confiance parfaite
    auto result = reconcile_chord(lower, true, std::nullopt, false);
    ASSERT_TRUE(result.chord.has_value());
    EXPECT_EQ(result.chord->root, 0);
    EXPECT_TRUE(result.held);
}

TEST(ReconcileChord, SeulUpperConfiantEtTenu) {
    auto upper = make_chord(7, 1.0);  // G
    auto result = reconcile_chord(std::nullopt, false, upper, true);
    ASSERT_TRUE(result.chord.has_value());
    EXPECT_EQ(result.chord->root, 7);
    EXPECT_TRUE(result.held);
}

TEST(ReconcileChord, LigneDeBasseSeuleNestPasUnAccordConfiant) {
    // Une seule note tenue produit une confiance faible (~0.36, mesure
    // empirique) -- ne doit pas etre traitee comme un accord reel.
    auto weak_bass_note = make_chord(0, 0.357);
    auto result = reconcile_chord(weak_bass_note, true, std::nullopt, false);
    // Ni confiant, ni tenu par la regle -- mais une valeur existe (lower),
    // donc renvoyee en repli, marquee non tenue.
    ASSERT_TRUE(result.chord.has_value());
    EXPECT_FALSE(result.held);
}

TEST(ReconcileChord, BasseLowerEtAccordUpperSimultanes) {
    // Exactement le scenario qui a motive cette fonctionnalite : main
    // gauche = ligne de basse (lower, confiance faible), main droite =
    // accord reel (upper, confiance forte).
    auto weak_bass_note = make_chord(0, 0.357);
    auto real_chord = make_chord(5, 1.0);  // F, accord reel
    auto result = reconcile_chord(weak_bass_note, true, real_chord, true);
    ASSERT_TRUE(result.chord.has_value());
    EXPECT_EQ(result.chord->root, 5);  // l'accord upper l'emporte, pas la basse lower
    EXPECT_TRUE(result.held);
}

TEST(ReconcileChord, DeuxAccordsConfiantsSimultanes_PlusHauteConfianceGagne) {
    auto lower = make_chord(0, 0.7);
    auto upper = make_chord(7, 0.95);
    auto result = reconcile_chord(lower, true, upper, true);
    ASSERT_TRUE(result.chord.has_value());
    EXPECT_EQ(result.chord->root, 7);  // upper, confiance plus haute
    EXPECT_TRUE(result.held);
}

TEST(ReconcileChord, DeuxAccordsConfiantsSimultanes_LowerGagneSiPlusConfiant) {
    auto lower = make_chord(0, 0.95);
    auto upper = make_chord(7, 0.7);
    auto result = reconcile_chord(lower, true, upper, true);
    ASSERT_TRUE(result.chord.has_value());
    EXPECT_EQ(result.chord->root, 0);  // lower, confiance plus haute
    EXPECT_TRUE(result.held);
}

TEST(ReconcileChord, EgaliteStricte_UpperDepartage) {
    auto lower = make_chord(0, 0.8);
    auto upper = make_chord(7, 0.8);
    auto result = reconcile_chord(lower, true, upper, true);
    ASSERT_TRUE(result.chord.has_value());
    EXPECT_EQ(result.chord->root, 7);  // egalite -> upper
    EXPECT_TRUE(result.held);
}

TEST(ReconcileChord, AucunTenuMaisDernierConnuRenvoyeNonTenu) {
    // Les deux claviers ont un accord "en memoire" (mains levees), aucun
    // n'est tenu -- doit renvoyer le dernier connu, marque non tenu, pour
    // laisser l'arrangeur continuer dessus.
    auto lower = make_chord(0, 1.0);
    auto upper = make_chord(7, 1.0);
    auto result = reconcile_chord(lower, false, upper, false);
    ASSERT_TRUE(result.chord.has_value());
    EXPECT_FALSE(result.held);
    // Priorite a upper dans le repli, par coherence avec la regle de
    // depart en cas d'egalite.
    EXPECT_EQ(result.chord->root, 7);
}
