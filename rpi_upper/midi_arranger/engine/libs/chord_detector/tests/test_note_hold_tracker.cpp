#include <gtest/gtest.h>

#include "chord_detector/note_hold_tracker.hpp"

using namespace arranger::chord_detector;
using Clock = std::chrono::steady_clock;

namespace {

class NoteHoldTrackerTest : public ::testing::Test {
protected:
    // Fenêtre de stabilisation courte (10 ms) pour des tests rapides et lisibles.
    NoteHoldTracker tracker{ChordAnalyzer(ChordTemplateLibrary::built_in_default()),
                            std::chrono::milliseconds(10)};
    Clock::time_point t0 = Clock::now();
};

}  // namespace

TEST_F(NoteHoldTrackerTest, ArpegeRapideNeGenereQuUnSeulChangement) {
    // C, E, G joués en arpège rapide (1 ms d'écart), bien en-dessous de la
    // fenêtre de stabilisation (10 ms).
    tracker.note_on(60, 90, t0);                              // C4
    tracker.note_on(64, 90, t0 + std::chrono::milliseconds(1));  // E4
    tracker.note_on(67, 90, t0 + std::chrono::milliseconds(2));  // G4

    // Poll trop tôt (avant la fin de la fenêtre depuis la dernière note) : rien.
    EXPECT_FALSE(tracker.poll(t0 + std::chrono::milliseconds(5)).has_value());

    // Poll après la fenêtre : un seul événement, l'accord complet C majeur.
    auto ev = tracker.poll(t0 + std::chrono::milliseconds(15));
    ASSERT_TRUE(ev.has_value());
    EXPECT_EQ(ev->chord.root, 0);
    EXPECT_EQ(ev->chord.quality, ChordQuality::Maj);
    EXPECT_TRUE(ev->chord_held);

    // Poll suivant sans nouvel événement MIDI : rien (déjà stabilisé).
    EXPECT_FALSE(tracker.poll(t0 + std::chrono::milliseconds(20)).has_value());
}

TEST_F(NoteHoldTrackerTest, NoteSousLaFenetreDeStabilisationIgnoree) {
    // C+E+G tenus, puis une note de passage (Db) pressée puis relâchée
    // rapidement, avant la fin de la fenêtre de stabilisation qui suit.
    tracker.note_on(60, 90, t0);
    tracker.note_on(64, 90, t0);
    tracker.note_on(67, 90, t0);
    ASSERT_TRUE(tracker.poll(t0 + std::chrono::milliseconds(15)).has_value());  // Cmaj confirmé

    auto passing_time = t0 + std::chrono::milliseconds(20);
    tracker.note_on(61, 70, passing_time);                                    // Db, note de passage
    tracker.note_off(61, passing_time + std::chrono::milliseconds(3));         // relâchée 3 ms après

    // On interroge après la fenêtre de stabilisation suivant le *dernier*
    // événement (le note_off) : la note de passage n'a jamais été seule
    // stable assez longtemps pour être évaluée.
    auto ev = tracker.poll(passing_time + std::chrono::milliseconds(15));
    // Comme l'accord (C maj) et l'état "tenu" n'ont pas changé, aucun
    // événement n'est émis -- ce qui prouve que la note de passage n'a rien
    // perturbé.
    EXPECT_FALSE(ev.has_value());
    ASSERT_TRUE(tracker.current_chord().has_value());
    EXPECT_EQ(tracker.current_chord()->quality, ChordQuality::Maj);
}

TEST_F(NoteHoldTrackerTest, HysteresisEmpecheOscillation) {
    // Reprend le cas d'ambiguïté déjà validé au niveau ChordAnalyzer
    // (voir ContinuiteResoutLaNoteDePassage) : {C,E,G,B,Db} peut se lire soit
    // Cmaj7 (+ Db en trop), soit Dbm7b5 (+ C en trop), les deux étant
    // mathématiquement proches. Ce test vérifie que le NoteHoldTracker
    // transmet bien current_chord() comme contexte à chaque analyse, ce qui
    // maintient Cmaj7 une fois établi -- au lieu de retester l'algorithme en
    // vase clos (déjà fait), on vérifie ici le câblage temps réel réel.
    tracker.note_on(60, 90, t0);  // C4
    tracker.note_on(64, 90, t0);  // E4
    tracker.note_on(67, 90, t0);  // G4
    tracker.note_on(71, 90, t0);  // B4 -> Cmaj7 sans ambiguïté
    auto established = tracker.poll(t0 + std::chrono::milliseconds(15));
    ASSERT_TRUE(established.has_value());
    EXPECT_EQ(established->chord.root, 0);
    EXPECT_EQ(established->chord.quality, ChordQuality::Maj7);

    // On ajoute Db (61) sans retirer les autres notes : {C,E,G,B,Db}.
    auto t1 = t0 + std::chrono::milliseconds(20);
    tracker.note_on(61, 70, t1);
    auto with_extra_note = tracker.poll(t1 + std::chrono::milliseconds(15));
    // Grâce à la continuité (Cmaj7 était l'accord courant), l'accord détecté
    // reste Cmaj7 : comme rien ne change (ni l'accord, ni l'état "tenu"),
    // aucun événement n'est émis -- c'est précisément la preuve que
    // l'hystérésis fonctionne (pas de flickering vers Dbm7b5).
    EXPECT_FALSE(with_extra_note.has_value());
    ASSERT_TRUE(tracker.current_chord().has_value());
    EXPECT_EQ(tracker.current_chord()->root, 0);
    EXPECT_EQ(tracker.current_chord()->quality, ChordQuality::Maj7);

    // Contre-épreuve : sans ce contexte préalable (tracker neuf), le même
    // ensemble de 5 notes ne donne pas nécessairement Cmaj7 -- ce qui prouve
    // que la continuité change bien le résultat, ce n'est pas un hasard de
    // pondération.
    NoteHoldTracker fresh_tracker{ChordAnalyzer(ChordTemplateLibrary::built_in_default()),
                                  std::chrono::milliseconds(10)};
    fresh_tracker.note_on(60, 90, t0);
    fresh_tracker.note_on(64, 90, t0);
    fresh_tracker.note_on(67, 90, t0);
    fresh_tracker.note_on(71, 90, t0);
    fresh_tracker.note_on(61, 90, t0);  // les 5 notes d'un coup, sans contexte préalable
    auto fresh_result = fresh_tracker.poll(t0 + std::chrono::milliseconds(15));
    ASSERT_TRUE(fresh_result.has_value());
    EXPECT_EQ(fresh_result->chord.root, 1);  // Db -> confirme l'ambiguïté sans contexte
    EXPECT_EQ(fresh_result->chord.quality, ChordQuality::HalfDiminished);
}

TEST_F(NoteHoldTrackerTest, SustainModeConserveAccordApresRelachement) {
    tracker.set_sustain_mode(true);

    tracker.note_on(60, 90, t0);
    tracker.note_on(64, 90, t0);
    tracker.note_on(67, 90, t0);
    auto ev = tracker.poll(t0 + std::chrono::milliseconds(15));
    ASSERT_TRUE(ev.has_value());
    EXPECT_TRUE(ev->chord_held);

    auto release_time = t0 + std::chrono::milliseconds(20);
    tracker.note_off(60, release_time);
    tracker.note_off(64, release_time);
    tracker.note_off(67, release_time);

    // En sustain_mode, le relâchement de toutes les notes ne doit générer
    // aucun événement : l'accord reste "tenu".
    auto after_release = tracker.poll(release_time + std::chrono::milliseconds(15));
    EXPECT_FALSE(after_release.has_value());
    EXPECT_TRUE(tracker.is_chord_held());
    ASSERT_TRUE(tracker.current_chord().has_value());
    EXPECT_EQ(tracker.current_chord()->quality, ChordQuality::Maj);
}

TEST_F(NoteHoldTrackerTest, SustainModeDesactiveEffaceAccordApresRelachement) {
    // sustain_mode désactivé (comportement par défaut).
    tracker.note_on(60, 90, t0);
    tracker.note_on(64, 90, t0);
    tracker.note_on(67, 90, t0);
    ASSERT_TRUE(tracker.poll(t0 + std::chrono::milliseconds(15)).has_value());
    EXPECT_TRUE(tracker.is_chord_held());

    auto release_time = t0 + std::chrono::milliseconds(20);
    tracker.note_off(60, release_time);
    tracker.note_off(64, release_time);
    tracker.note_off(67, release_time);

    auto ev = tracker.poll(release_time + std::chrono::milliseconds(15));
    ASSERT_TRUE(ev.has_value());
    EXPECT_FALSE(ev->chord_held);
    // Le champ `chord` reste le dernier accord connu (C maj) : c'est ce que
    // la batterie/basse continueront de jouer, seul piano/guitare/cordes
    // doivent être suspendus en aval (pattern_sequencer), pas ChordChangedEvent.
    EXPECT_EQ(ev->chord.quality, ChordQuality::Maj);
    EXPECT_FALSE(tracker.is_chord_held());
    ASSERT_TRUE(tracker.current_chord().has_value());
    EXPECT_EQ(tracker.current_chord()->quality, ChordQuality::Maj);
}
