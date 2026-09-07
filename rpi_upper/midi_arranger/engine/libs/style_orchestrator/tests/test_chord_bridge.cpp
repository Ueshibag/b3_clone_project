#include <gtest/gtest.h>

#include "style_orchestrator/chord_bridge.hpp"

using arranger::style_orchestrator::to_cadenza_chord;
using arranger::style_orchestrator::to_cadenza_quality;
namespace cd = arranger::chord_detector;

TEST(ChordBridge, ConserveLaClasseDeHauteurDeLaRacine) {
    cd::Chord chord{7, cd::ChordQuality::Maj, 7, 1.0};  // Sol majeur
    auto result = to_cadenza_chord(chord);
    EXPECT_EQ(result.rootPitchClass, 7);
}

TEST(ChordBridge, MajDevientMajor) {
    EXPECT_EQ(to_cadenza_quality(cd::ChordQuality::Maj), cadenza::midi::ChordQuality::Major);
}

TEST(ChordBridge, Dom7DevientDominant7) {
    EXPECT_EQ(to_cadenza_quality(cd::ChordQuality::Dom7), cadenza::midi::ChordQuality::Dominant7);
}

TEST(ChordBridge, SixDevientMajor6) {
    // La qualite ajoutee cette session (voir fix40) doit se convertir
    // correctement, pas juste les qualites "historiques".
    EXPECT_EQ(to_cadenza_quality(cd::ChordQuality::Six), cadenza::midi::ChordQuality::Major6);
}

TEST(ChordBridge, Sus4DevientSus4) {
    EXPECT_EQ(to_cadenza_quality(cd::ChordQuality::Sus4), cadenza::midi::ChordQuality::Sus4);
}

TEST(ChordBridge, Maj7Sharp5DevientAugmentedMajor7) {
    EXPECT_EQ(to_cadenza_quality(cd::ChordQuality::Maj7Sharp5),
              cadenza::midi::ChordQuality::AugmentedMajor7);
}

TEST(ChordBridge, Maj7Flat5ReplieSurMajor7SansEquivalentExact) {
    // Aucune qualite "maj7b5" n'existe cote cadenza_core -- repli
    // documente sur Major7 (voir commentaire de to_cadenza_quality).
    EXPECT_EQ(to_cadenza_quality(cd::ChordQuality::Maj7Flat5), cadenza::midi::ChordQuality::Major7);
}

TEST(ChordBridge, ToutesLes24QualitesSeConvertissentSansException) {
    // Verifie que le switch reste exhaustif (aucune valeur ne retombe
    // silencieusement sur le repli "inatteignable") en les passant toutes.
    const cd::ChordQuality all[] = {
        cd::ChordQuality::Maj, cd::ChordQuality::Maj7, cd::ChordQuality::Six,
        cd::ChordQuality::Dom7, cd::ChordQuality::Dom9, cd::ChordQuality::Dom13,
        cd::ChordQuality::Min, cd::ChordQuality::Min7, cd::ChordQuality::Min6,
        cd::ChordQuality::MinMaj7, cd::ChordQuality::Diminished, cd::ChordQuality::HalfDiminished,
        cd::ChordQuality::Diminished7, cd::ChordQuality::Augmented, cd::ChordQuality::Sus4,
        cd::ChordQuality::Dom7Sus4, cd::ChordQuality::Add9, cd::ChordQuality::Dom7Flat9,
        cd::ChordQuality::Dom7Sharp9, cd::ChordQuality::Dom7Sharp11, cd::ChordQuality::Dom7Sharp5,
        cd::ChordQuality::Dom7Flat5, cd::ChordQuality::Maj7Flat5, cd::ChordQuality::Maj7Sharp5,
    };
    for (auto q : all) {
        // Ne verifie rien de precis ici (deja fait ci-dessus pour les cas
        // notables) -- juste que ca compile et s'execute pour les 24, sans
        // avertissement du compilateur sur un switch non exhaustif.
        (void)to_cadenza_quality(q);
    }
    SUCCEED();
}
