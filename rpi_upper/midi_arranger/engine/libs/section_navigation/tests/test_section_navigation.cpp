#include <gtest/gtest.h>

#include "section_navigation/section_navigation.hpp"

using namespace arranger::section_navigation;
namespace ca = cadenza::arranger;

namespace {

// Style construit en memoire, avec les memes sections que BarryDisco
// (intro SANS lettre + introB + introC -- jamais introA -- voir la
// verification faite plus tot cette session avec sty-to-cstyle --verbose),
// plus mainA-D et quelques fills, pour tester les cas reels de repli.
ca::Style build_barrydisco_like_style() {
    ca::Style style;
    auto add = [&](const std::string& name) {
        ca::Section sec;
        sec.name = name;
        style.sections.push_back(sec);
    };
    add("intro");   // pas de lettre -- cas reel confirme sur BarryDisco
    add("introB");
    add("introC");
    add("mainA");
    add("mainB");
    add("mainC");
    add("mainD");
    add("fillAA");
    add("fillBB");
    add("fillCC");
    add("fillDD");
    add("fillBA");  // seule vraie transition composee dans ce style
    add("ending");
    add("endingB");
    add("endingC");
    return style;
}

}  // namespace

TEST(FindSectionByLetter, LettreExacteTrouvee) {
    auto style = build_barrydisco_like_style();
    const auto* sec = find_section_by_letter(style, "main", 'B');
    ASSERT_NE(sec, nullptr);
    EXPECT_EQ(sec->name, "mainB");
}

TEST(FindSectionByLetter, LettreAReplieSurVarianteNonLettreeSiPresente) {
    // Cas reel BarryDisco : "introA" n'existe pas, mais "intro" (sans
    // lettre) si -- doit etre trouve pour la lettre 'A' specifiquement.
    auto style = build_barrydisco_like_style();
    const auto* sec = find_section_by_letter(style, "intro", 'A');
    ASSERT_NE(sec, nullptr);
    EXPECT_EQ(sec->name, "intro");
}

TEST(FindSectionByLetter, LettreBNeReplieJamaisSurVarianteNonLettree) {
    // Le repli ne s'applique qu'a 'A' -- si "mainB" n'existait pas (pas le
    // cas ici, mais teste le principe avec ending), il ne doit PAS y avoir
    // de repli silencieux vers "ending" tout court pour la lettre 'B'.
    ca::Style style;
    ca::Section ending; ending.name = "ending";  // pas de "endingB"
    style.sections.push_back(ending);
    const auto* sec = find_section_by_letter(style, "ending", 'B');
    EXPECT_EQ(sec, nullptr);
}

TEST(FindSectionByLetter, InsensibleALaCasseDeLaLettreRecue) {
    auto style = build_barrydisco_like_style();
    const auto* sec = find_section_by_letter(style, "main", 'b');  // minuscule
    ASSERT_NE(sec, nullptr);
    EXPECT_EQ(sec->name, "mainB");
}

TEST(FindSectionByLetter, LettreIntrouvableRenvoieNullopt) {
    auto style = build_barrydisco_like_style();
    EXPECT_EQ(find_section_by_letter(style, "main", 'Z'), nullptr);
}

TEST(FindTransitionFill, TransitionExacteTrouvee) {
    auto style = build_barrydisco_like_style();
    const auto* fill = find_transition_fill(style, 'B', 'A');  // fillBA existe reellement
    ASSERT_NE(fill, nullptr);
    EXPECT_EQ(fill->name, "fillBA");
}

TEST(FindTransitionFill, ReplieSurFillSurPlaceSiTransitionAbsente) {
    // fillAB n'existe pas dans ce style (seule fillBA a ete composee) --
    // doit retomber sur fillAA (sur place du point de depart).
    auto style = build_barrydisco_like_style();
    const auto* fill = find_transition_fill(style, 'A', 'B');
    ASSERT_NE(fill, nullptr);
    EXPECT_EQ(fill->name, "fillAA");
}

TEST(FindTransitionFill, RienDuToutRenvoieNullopt) {
    ca::Style style;  // aucun fill du tout
    EXPECT_EQ(find_transition_fill(style, 'A', 'B'), nullptr);
}

TEST(FindSectionByPrefix, TrouveLePremierMatchInsensibleALaCasse) {
    auto style = build_barrydisco_like_style();
    const auto* sec = find_section_by_prefix(style, "ENDING");
    ASSERT_NE(sec, nullptr);
    EXPECT_EQ(sec->name, "ending");
}

TEST(FindFillSection, PreferELeFillDeLaSectionCourante) {
    auto style = build_barrydisco_like_style();
    const auto* fill = find_fill_section(style, "mainC");
    ASSERT_NE(fill, nullptr);
    EXPECT_EQ(fill->name, "fillCC");
}

TEST(FindFillSection, ReplieSurLePremierFillDisponibleSiAucunPourCetteSection) {
    ca::Style style;
    ca::Section fill_zz; fill_zz.name = "fillZZ";
    style.sections.push_back(fill_zz);
    const auto* fill = find_fill_section(style, "mainQ");  // "fillQ..." n'existe pas
    ASSERT_NE(fill, nullptr);
    EXPECT_EQ(fill->name, "fillZZ");
}
