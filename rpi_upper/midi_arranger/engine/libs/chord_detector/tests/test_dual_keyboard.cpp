#include <gtest/gtest.h>

#include "chord_detector/dual_keyboard.hpp"

using namespace arranger::chord_detector;
using Clock = std::chrono::steady_clock;

namespace {
Chord make_chord(std::uint8_t root, double confidence) {
    return Chord{root, ChordQuality::Maj, root, confidence};
}

// Epoch (time_point{}) sert de "pas encore confirmé" dans les tests qui ne
// portent pas sur la fraîcheur -- reconcile_chord() ne le traite pas
// spécialement, c'est juste la valeur par défaut la plus commode ici.
constexpr Clock::time_point kEpoch{};
}  // namespace

TEST(ReconcileChord, RienDesDeuxCotesRenvoieRienNonTenu) {
    auto result = reconcile_chord(std::nullopt, false, kEpoch, std::nullopt, false, kEpoch);
    EXPECT_FALSE(result.chord.has_value());
    EXPECT_FALSE(result.held);
}

TEST(ReconcileChord, SeulLowerConfiantEtTenu) {
    auto lower = make_chord(0, 1.0);  // C, confiance parfaite
    auto result = reconcile_chord(lower, true, kEpoch, std::nullopt, false, kEpoch);
    ASSERT_TRUE(result.chord.has_value());
    EXPECT_EQ(result.chord->root, 0);
    EXPECT_TRUE(result.held);
}

TEST(ReconcileChord, SeulUpperConfiantEtTenu) {
    auto upper = make_chord(7, 1.0);  // G
    auto result = reconcile_chord(std::nullopt, false, kEpoch, upper, true, kEpoch);
    ASSERT_TRUE(result.chord.has_value());
    EXPECT_EQ(result.chord->root, 7);
    EXPECT_TRUE(result.held);
}

TEST(ReconcileChord, LigneDeBasseSeuleNestPasUnAccordConfiant) {
    // Une seule note tenue produit une confiance faible (~0.36, mesure
    // empirique) -- ne doit pas etre traitee comme un accord reel.
    auto weak_bass_note = make_chord(0, 0.357);
    auto result = reconcile_chord(weak_bass_note, true, kEpoch, std::nullopt, false, kEpoch);
    // Ni confiant, ni tenu par la regle -- mais une valeur existe (lower),
    // donc renvoyee en repli, marquee non tenue.
    ASSERT_TRUE(result.chord.has_value());
    EXPECT_FALSE(result.held);
}

TEST(ReconcileChord, BasseLowerEtAccordUpperSimultanes) {
    // Exactement le scenario qui a motive cette fonctionnalite : main
    // gauche = ligne de basse (lower, confiance faible), main droite =
    // accord reel (upper, confiance forte). Meme horodatage des deux cotes
    // -- ce cas ne depend pas de la fraicheur, seul le seuil de confiance
    // (kMinChordConfidence) ecarte la ligne de basse.
    auto weak_bass_note = make_chord(0, 0.357);
    auto real_chord = make_chord(5, 1.0);  // F, accord reel
    auto result = reconcile_chord(weak_bass_note, true, kEpoch, real_chord, true, kEpoch);
    ASSERT_TRUE(result.chord.has_value());
    EXPECT_EQ(result.chord->root, 5);  // l'accord upper l'emporte, pas la basse lower
    EXPECT_TRUE(result.held);
}

TEST(ReconcileChord, DeuxAccordsConfiantsSimultanes_LePlusRecentGagne) {
    // La confidence brute n'est plus le critere de depart : deux triades
    // completes valent toujours ~1.0, donc en pratique c'est presque
    // toujours une egalite -- voir le test ConfianceEgaleMaisLowerPlusRecent
    // ci-dessous pour le cas qui a motive ce changement. Ici, upper est
    // simplement confirme plus tard que lower, pour montrer que la
    // confidence seule n'importe plus.
    auto lower = make_chord(0, 0.95);
    auto upper = make_chord(7, 0.7);
    auto t0 = Clock::now();
    auto t1 = t0 + std::chrono::milliseconds(50);
    auto result = reconcile_chord(lower, true, t0, upper, true, t1);
    ASSERT_TRUE(result.chord.has_value());
    EXPECT_EQ(result.chord->root, 7);  // upper, confirme plus recemment (malgre une confidence plus faible)
    EXPECT_TRUE(result.held);
}

TEST(ReconcileChord, DeuxAccordsConfiantsSimultanes_ConfianceEgaleMaisLowerPlusRecent) {
    // LE scenario du bug rapporte : accord tenu (via sustain_mode) sur
    // upper, confidence 1.0 (triade complete), puis un nouvel accord
    // fraichement joue sur lower, confidence 1.0 egalement (autre triade
    // complete). Avant ce correctif, l'egalite de confidence faisait
    // toujours gagner upper, quelle que soit la fraicheur -- masquant
    // indefiniment le nouvel accord du lower tant que le sustain tenait
    // l'ancien accord de l'upper. Desormais, le plus recemment confirme
    // gagne.
    auto lower = make_chord(5, 1.0);   // F, vient d'etre joue
    auto upper = make_chord(0, 1.0);   // C, tenu en memoire par le sustain (ancien)
    auto t_upper_confirmed = Clock::now();
    auto t_lower_confirmed = t_upper_confirmed + std::chrono::milliseconds(800);  // joue bien apres
    auto result = reconcile_chord(lower, true, t_lower_confirmed, upper, true, t_upper_confirmed);
    ASSERT_TRUE(result.chord.has_value());
    EXPECT_EQ(result.chord->root, 5);  // lower (F) l'emporte : plus recent que le C sustained de l'upper
    EXPECT_TRUE(result.held);
}

TEST(ReconcileChord, EgaliteStricteDesHorodatages_UpperDepartage) {
    auto lower = make_chord(0, 0.8);
    auto upper = make_chord(7, 0.8);
    auto same_time = Clock::now();
    auto result = reconcile_chord(lower, true, same_time, upper, true, same_time);
    ASSERT_TRUE(result.chord.has_value());
    EXPECT_EQ(result.chord->root, 7);  // egalite stricte des horodatages -> upper
    EXPECT_TRUE(result.held);
}

TEST(ReconcileChord, AucunTenuMaisDernierConnuRenvoyeNonTenu) {
    // Les deux claviers ont un accord "en memoire" (mains levees), aucun
    // n'est tenu -- doit renvoyer le plus recemment confirme, marque non
    // tenu, pour laisser l'arrangeur continuer dessus.
    auto lower = make_chord(0, 1.0);
    auto upper = make_chord(7, 1.0);
    auto t0 = Clock::now();
    auto t1 = t0 + std::chrono::milliseconds(50);
    auto result = reconcile_chord(lower, false, t1, upper, false, t0);
    ASSERT_TRUE(result.chord.has_value());
    EXPECT_FALSE(result.held);
    EXPECT_EQ(result.chord->root, 0);  // lower, plus recemment confirme
}
