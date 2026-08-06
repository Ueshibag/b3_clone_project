#include <gtest/gtest.h>

#include <vector>

#include "transport_fsm/transport_fsm.hpp"

using namespace arranger::transport_fsm;
using arranger::style_library::Style;

namespace {

Style build_full_style() {
    Style style;
    style.sections["intro"] = {"intro_a"};
    style.sections["main"] = {"main_a", "main_b"};
    style.sections["fill"] = {"fill_a", "fill_b"};
    style.sections["break"] = {"break_a"};
    style.sections["ending"] = {"ending_a"};
    return style;
}

Style build_style_without_intro_and_ending() {
    Style style;
    style.sections["main"] = {"main_a", "main_b"};
    style.sections["fill"] = {"fill_a"};
    return style;
}

Style build_style_with_multiple_intro_ending_variants() {
    Style style;
    style.sections["intro"] = {"intro_a", "intro_b", "intro_c"};
    style.sections["main"] = {"main_a"};
    style.sections["ending"] = {"ending_a", "ending_b"};
    return style;
}

}  // namespace

TEST(TransportFSM, EtatInitialArreteEtSilencieux) {
    Style style = build_full_style();
    TransportFSM fsm(style);
    EXPECT_TRUE(fsm.is_stopped());
    EXPECT_EQ(fsm.state(), TransportState::Stopped);
}

TEST(TransportFSM, SequenceDeDemarrageIntroPuisCorps) {
    Style style = build_full_style();
    TransportFSM fsm(style);

    fsm.request_start();
    EXPECT_EQ(fsm.advance_to_next_pattern(), "intro_a");
    EXPECT_EQ(fsm.state(), TransportState::Intro);

    EXPECT_EQ(fsm.advance_to_next_pattern(), "main_a");
    EXPECT_EQ(fsm.state(), TransportState::Main);
}

TEST(TransportFSM, DemarrageSansIntroVaDirectementAuCorps) {
    Style style = build_style_without_intro_and_ending();
    TransportFSM fsm(style);

    fsm.request_start();
    EXPECT_EQ(fsm.advance_to_next_pattern(), "main_a");
    EXPECT_EQ(fsm.state(), TransportState::Main);
}

TEST(TransportFSM, RotationDesVariantesDuCorpsSansDemandeParticuliere) {
    Style style = build_full_style();
    TransportFSM fsm(style);
    fsm.request_start();
    (void)fsm.advance_to_next_pattern();  // intro_a
    (void)fsm.advance_to_next_pattern();  // main_a (1ère variante)

    EXPECT_EQ(fsm.advance_to_next_pattern(), "main_b");
    EXPECT_EQ(fsm.advance_to_next_pattern(), "main_a");
    EXPECT_EQ(fsm.advance_to_next_pattern(), "main_b");
}

TEST(TransportFSM, FillPendantLeCorpsPuisRetourAuCorps) {
    Style style = build_full_style();
    TransportFSM fsm(style);
    fsm.request_start();
    (void)fsm.advance_to_next_pattern();  // intro_a
    (void)fsm.advance_to_next_pattern();  // main_a

    fsm.request_fill();
    EXPECT_EQ(fsm.advance_to_next_pattern(), "fill_a");
    EXPECT_EQ(fsm.state(), TransportState::Fill);

    // Retour automatique au corps après un seul cycle de fill, sans qu'on
    // ait besoin de redemander quoi que ce soit.
    EXPECT_EQ(fsm.advance_to_next_pattern(), "main_b");
    EXPECT_EQ(fsm.state(), TransportState::Main);
}

TEST(TransportFSM, FillIgnoreSiPasEnTrainDeJouerLeCorps) {
    Style style = build_full_style();
    TransportFSM fsm(style);

    // Demande de fill alors que le transport est à l'arrêt : sans effet.
    fsm.request_fill();
    fsm.request_start();
    EXPECT_EQ(fsm.advance_to_next_pattern(), "intro_a");  // pas de fill inséré
    EXPECT_EQ(fsm.advance_to_next_pattern(), "main_a");
}

TEST(TransportFSM, BreakPendantLeCorpsPuisRetourAuCorps) {
    Style style = build_full_style();
    TransportFSM fsm(style);
    fsm.request_start();
    (void)fsm.advance_to_next_pattern();  // intro_a
    (void)fsm.advance_to_next_pattern();  // main_a

    fsm.request_break();
    EXPECT_EQ(fsm.advance_to_next_pattern(), "break_a");
    EXPECT_EQ(fsm.state(), TransportState::Break);

    EXPECT_EQ(fsm.advance_to_next_pattern(), "main_b");
    EXPECT_EQ(fsm.state(), TransportState::Main);
}

TEST(TransportFSM, StopPendantLeCorpsDeclencheLendingPuisSArrete) {
    Style style = build_full_style();
    TransportFSM fsm(style);
    fsm.request_start();
    (void)fsm.advance_to_next_pattern();  // intro_a
    (void)fsm.advance_to_next_pattern();  // main_a

    fsm.request_stop();
    EXPECT_EQ(fsm.advance_to_next_pattern(), "ending_a");
    EXPECT_EQ(fsm.state(), TransportState::Ending);
    EXPECT_FALSE(fsm.is_stopped());  // l'ending doit encore se jouer

    EXPECT_EQ(fsm.advance_to_next_pattern(), "");
    EXPECT_TRUE(fsm.is_stopped());
}

TEST(TransportFSM, StopSansEndingVaDirectementALArret) {
    Style style = build_style_without_intro_and_ending();
    TransportFSM fsm(style);
    fsm.request_start();
    (void)fsm.advance_to_next_pattern();  // main_a

    fsm.request_stop();
    EXPECT_EQ(fsm.advance_to_next_pattern(), "");
    EXPECT_TRUE(fsm.is_stopped());
}

TEST(TransportFSM, StopPendantUnFillDeclencheLendingDirectementSansRetourAuCorps) {
    Style style = build_full_style();
    TransportFSM fsm(style);
    fsm.request_start();
    (void)fsm.advance_to_next_pattern();  // intro_a
    (void)fsm.advance_to_next_pattern();  // main_a
    fsm.request_fill();
    (void)fsm.advance_to_next_pattern();  // fill_a -- état Fill
    ASSERT_EQ(fsm.state(), TransportState::Fill);

    // Le stop arrive PENDANT le fill : il doit être honoré directement à la
    // fin du fill, sans détour forcé par le corps du morceau.
    fsm.request_stop();
    EXPECT_EQ(fsm.advance_to_next_pattern(), "ending_a");
    EXPECT_EQ(fsm.state(), TransportState::Ending);
}

TEST(TransportFSM, AppelsRepetesPendantLArretRestentSilencieux) {
    Style style = build_full_style();
    TransportFSM fsm(style);
    for (int i = 0; i < 5; ++i) {
        EXPECT_EQ(fsm.advance_to_next_pattern(), "");
        EXPECT_TRUE(fsm.is_stopped());
    }
}

TEST(TransportFSM, DemarrerPendantLaLectureEstSansEffet) {
    Style style = build_full_style();
    TransportFSM fsm(style);
    fsm.request_start();
    (void)fsm.advance_to_next_pattern();  // intro_a
    (void)fsm.advance_to_next_pattern();  // main_a

    fsm.request_start();  // déjà en train de jouer : sans effet
    EXPECT_EQ(fsm.advance_to_next_pattern(), "main_b");
    EXPECT_EQ(fsm.state(), TransportState::Main);
}

// --- Sélection explicite de variante intro/ending ---------------------------

TEST(TransportFSM, CompteDesVariantesIntroEtEnding) {
    Style style = build_style_with_multiple_intro_ending_variants();
    TransportFSM fsm(style);
    EXPECT_EQ(fsm.intro_variant_count(), 3u);
    EXPECT_EQ(fsm.ending_variant_count(), 2u);

    Style empty_style = build_style_without_intro_and_ending();
    TransportFSM fsm2(empty_style);
    EXPECT_EQ(fsm2.intro_variant_count(), 0u);
    EXPECT_EQ(fsm2.ending_variant_count(), 0u);
}

TEST(TransportFSM, DemarrageAvecVarianteDIntroExplicite) {
    Style style = build_style_with_multiple_intro_ending_variants();
    TransportFSM fsm(style);

    fsm.request_start(2);  // demande explicitement "intro_c"
    EXPECT_EQ(fsm.advance_to_next_pattern(), "intro_c");
    EXPECT_EQ(fsm.state(), TransportState::Intro);
}

TEST(TransportFSM, ArretAvecVarianteDEndingExplicite) {
    Style style = build_style_with_multiple_intro_ending_variants();
    TransportFSM fsm(style);
    fsm.request_start();
    (void)fsm.advance_to_next_pattern();  // intro (rotation)
    (void)fsm.advance_to_next_pattern();  // main_a

    fsm.request_stop(1);  // demande explicitement "ending_b"
    EXPECT_EQ(fsm.advance_to_next_pattern(), "ending_b");
    EXPECT_EQ(fsm.state(), TransportState::Ending);
}

TEST(TransportFSM, IndexDeVarianteHorsLimitesLeveUneException) {
    Style style = build_style_with_multiple_intro_ending_variants();
    TransportFSM fsm(style);

    EXPECT_THROW(fsm.request_start(3), std::out_of_range);   // seulement 0,1,2 valides
    EXPECT_THROW(fsm.request_stop(2), std::out_of_range);    // seulement 0,1 valides
}

TEST(TransportFSM, VarianteExplicitePourStyleSansSectionLeveUneException) {
    Style style = build_style_without_intro_and_ending();
    TransportFSM fsm(style);

    EXPECT_THROW(fsm.request_start(0), std::out_of_range);
    EXPECT_THROW(fsm.request_stop(0), std::out_of_range);
}

TEST(TransportFSM, VarianteExpliciteNePerturbePasLaRotationAutomatiqueSuivante) {
    Style style = build_style_with_multiple_intro_ending_variants();
    TransportFSM fsm(style);

    // Premier démarrage : variante explicite "intro_c" (index 2).
    fsm.request_start(2);
    EXPECT_EQ(fsm.advance_to_next_pattern(), "intro_c");
    (void)fsm.advance_to_next_pattern();  // main_a

    fsm.request_stop(0);  // ending_a explicite
    EXPECT_EQ(fsm.advance_to_next_pattern(), "ending_a");
    (void)fsm.advance_to_next_pattern();  // -> Stopped

    // Second démarrage : sans index cette fois -> rotation automatique,
    // qui doit reprendre normalement à "intro_a" (jamais utilisée par la
    // rotation, puisque le premier démarrage avait demandé un index explicite).
    fsm.request_start();
    EXPECT_EQ(fsm.advance_to_next_pattern(), "intro_a");
}

TEST(TransportFSM, FillsConsecutifsTournentSurTouteLesVariantesSansRepetitionImmediate) {
    // Reproduit exactement la situation réelle du style Chicago Blues Shuffle :
    // 5 variantes de fill (fill_aa, fill_bb, fill_cc, fill_dd, fill_ba). Chaque
    // fill demandé pendant qu'on joue le corps doit être différent du
    // précédent, jusqu'à ce que le cycle complet des 5 soit épuisé, puis
    // recommencer depuis le début (round-robin), jamais deux fois de suite
    // le même.
    Style style;
    style.sections["main"] = {"main_a"};
    style.sections["fill"] = {"fill_aa", "fill_bb", "fill_cc", "fill_dd", "fill_ba"};
    TransportFSM fsm(style);

    fsm.request_start();
    (void)fsm.advance_to_next_pattern();  // main_a (pas d'intro dans ce style)

    std::vector<std::string> fills_obtenus;
    for (int i = 0; i < 7; ++i) {  // plus que 5, pour vérifier le retour au début
        fsm.request_fill();
        fills_obtenus.push_back(fsm.advance_to_next_pattern());  // le fill
        ASSERT_EQ(fsm.state(), TransportState::Fill);
        (void)fsm.advance_to_next_pattern();  // retour automatique au corps
        ASSERT_EQ(fsm.state(), TransportState::Main);
    }

    // Les 5 premiers sont tous différents, dans l'ordre du style.
    EXPECT_EQ(fills_obtenus[0], "fill_aa");
    EXPECT_EQ(fills_obtenus[1], "fill_bb");
    EXPECT_EQ(fills_obtenus[2], "fill_cc");
    EXPECT_EQ(fills_obtenus[3], "fill_dd");
    EXPECT_EQ(fills_obtenus[4], "fill_ba");
    // Le 6e reboucle sur le premier -- mais reste différent de celui
    // qui vient d'être joué juste avant (fill_ba).
    EXPECT_EQ(fills_obtenus[5], "fill_aa");
    EXPECT_NE(fills_obtenus[5], fills_obtenus[4]);
    EXPECT_EQ(fills_obtenus[6], "fill_bb");
    EXPECT_NE(fills_obtenus[6], fills_obtenus[5]);

    // Vérification globale : jamais deux fills consécutifs identiques.
    for (std::size_t i = 1; i < fills_obtenus.size(); ++i) {
        EXPECT_NE(fills_obtenus[i], fills_obtenus[i - 1])
            << "fill #" << i << " identique au precedent";
    }
}
