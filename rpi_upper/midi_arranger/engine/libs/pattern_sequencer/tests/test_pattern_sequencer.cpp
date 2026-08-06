#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>

#include "pattern_sequencer/pattern_sequencer.hpp"

using namespace arranger::pattern_sequencer;
using namespace arranger::style_library;
using arranger::chord_detector::Chord;
using arranger::chord_detector::ChordQuality;

namespace {

// Construit un style minimal mais réaliste, directement en mémoire (sans
// passer par StyleLoader/MidiFile) pour isoler complètement les tests de
// pattern_sequencer -- voir docs/specs/spec_bibliotheque_styles.md pour la
// justification de cette approche de test par composant.
Style build_test_style() {
    Style style;
    style.id = "test_style";
    style.instruments["drums"] = InstrumentConfig{9, std::nullopt, "test_kit"};
    style.instruments["bass"] = InstrumentConfig{1, std::uint8_t{33}, std::nullopt};
    style.instruments["piano"] = InstrumentConfig{4, std::uint8_t{0}, std::nullopt};

    Pattern pattern;
    pattern.id = "test_pattern";
    pattern.reference_chord = "Cmaj7";
    pattern.ticks_per_quarter_note = 480;
    pattern.length_ticks = 960;

    // Batterie (Absolute) : grosse caisse + charleston.
    PatternTrack drums;
    drums.instrument_name = "drums";
    drums.roles.mode = TrackMode::Absolute;
    drums.midi.notes = {
        {0, 60, 0, 36, 110},
        {240, 300, 0, 42, 70},
    };
    pattern.tracks.push_back(drums);

    // Basse (ChordRelative) : fondamentale puis quinte.
    PatternTrack bass;
    bass.instrument_name = "bass";
    bass.roles.mode = TrackMode::ChordRelative;
    bass.roles.default_role = HarmonicRole::Root;
    bass.roles.note_roles = {{36, HarmonicRole::Root}, {43, HarmonicRole::Fifth}};
    bass.midi.notes = {
        {0, 480, 0, 36, 100},
        {480, 960, 0, 43, 90},
    };
    pattern.tracks.push_back(bass);

    // Piano (ChordRelativeVoicing, shell_3_7) : un seul "hit" de 2 notes
    // simultanées tenu toute la mesure.
    PatternTrack piano;
    piano.instrument_name = "piano";
    piano.roles.mode = TrackMode::ChordRelativeVoicing;
    piano.roles.voicing_style = "shell_3_7";
    piano.midi.notes = {
        {0, 960, 0, 64, 80},  // E4
        {0, 960, 0, 71, 75},  // B4
    };
    pattern.tracks.push_back(piano);

    style.sections["main"] = {"test_pattern"};
    style.patterns["test_pattern"] = std::move(pattern);
    return style;
}

}  // namespace

TEST(PatternSequencer, RenduDeBaseAvecAccordIdentiqueALaReference) {
    Style style = build_test_style();
    PatternSequencer seq(style);

    Chord cmaj7{0, ChordQuality::Maj7, 0, 1.0};
    auto events = seq.render("test_pattern", /*tempo_bpm=*/120.0, cmaj7, /*chord_held=*/true);

    // 2 (batterie) + 2 (basse) + 2 (piano) = 6 événements.
    ASSERT_EQ(events.size(), 6u);

    const double ms_per_tick = 60000.0 / 120.0 / 480.0;

    int drums_found = 0, bass_found = 0, piano_found = 0;
    for (const auto& ev : events) {
        if (ev.instrument_name == "drums") {
            ++drums_found;
            EXPECT_EQ(ev.channel, 9);
        } else if (ev.instrument_name == "bass") {
            ++bass_found;
            EXPECT_EQ(ev.channel, 1);
            // L'accord cible == l'accord de référence : les notes ne bougent pas.
            EXPECT_TRUE(ev.note == 36 || ev.note == 43);
        } else if (ev.instrument_name == "piano") {
            ++piano_found;
            EXPECT_EQ(ev.channel, 4);
            EXPECT_TRUE(ev.note == 64 || ev.note == 71);
        }
    }
    EXPECT_EQ(drums_found, 2);
    EXPECT_EQ(bass_found, 2);
    EXPECT_EQ(piano_found, 2);

    // Vérifie la conversion tick -> ms pour un événement connu (charleston à 240 ticks).
    auto it = std::find_if(events.begin(), events.end(), [](const ScheduledNoteEvent& e) {
        return e.instrument_name == "drums" && e.note == 42;
    });
    ASSERT_NE(it, events.end());
    EXPECT_DOUBLE_EQ(it->start_ms, 240.0 * ms_per_tick);
    EXPECT_DOUBLE_EQ(it->duration_ms, 60.0 * ms_per_tick);
}

TEST(PatternSequencer, TransposeCorrectementVersUnAutreAccord) {
    Style style = build_test_style();
    PatternSequencer seq(style);

    Chord dm7{2, ChordQuality::Min7, 2, 1.0};
    auto events = seq.render("test_pattern", 120.0, dm7, true);

    int bass_found = 0;
    for (const auto& ev : events) {
        if (ev.instrument_name != "bass") continue;
        ++bass_found;
        // Fondamentale D (38) et quinte A (45) de Dm7, mêmes registres qu'à l'origine.
        EXPECT_TRUE(ev.note == 38 || ev.note == 45) << "note obtenue: " << static_cast<int>(ev.note);
    }
    EXPECT_EQ(bass_found, 2);
}

TEST(PatternSequencer, InstrumentDesactiveNeGenereAucunEvenement) {
    Style style = build_test_style();
    PatternSequencer seq(style);
    seq.set_instrument_enabled("drums", false);

    Chord cmaj7{0, ChordQuality::Maj7, 0, 1.0};
    auto events = seq.render("test_pattern", 120.0, cmaj7, true);

    for (const auto& ev : events) EXPECT_NE(ev.instrument_name, "drums");
    // Basse et piano toujours présents.
    EXPECT_TRUE(std::any_of(events.begin(), events.end(),
                             [](const ScheduledNoteEvent& e) { return e.instrument_name == "bass"; }));
    EXPECT_TRUE(std::any_of(events.begin(), events.end(),
                             [](const ScheduledNoteEvent& e) { return e.instrument_name == "piano"; }));
}

TEST(PatternSequencer, AccordNonTenuSuspendPianoMaisPasBatterieNiBasse) {
    Style style = build_test_style();
    PatternSequencer seq(style);

    Chord cmaj7{0, ChordQuality::Maj7, 0, 1.0};
    auto events = seq.render("test_pattern", 120.0, cmaj7, /*chord_held=*/false);

    bool has_drums = false, has_bass = false, has_piano = false;
    for (const auto& ev : events) {
        if (ev.instrument_name == "drums") has_drums = true;
        if (ev.instrument_name == "bass") has_bass = true;
        if (ev.instrument_name == "piano") has_piano = true;
    }
    EXPECT_TRUE(has_drums);
    EXPECT_TRUE(has_bass);
    EXPECT_FALSE(has_piano);  // suspendu, voir docs/specs/spec_detecteur_accords.md §8
}

TEST(PatternSequencer, ConduiteDesVoixEntreDeuxRendusSuccessifs) {
    Style style = build_test_style();
    PatternSequencer seq(style);

    Chord cmaj7{0, ChordQuality::Maj7, 0, 1.0};
    Chord dm7{2, ChordQuality::Min7, 2, 1.0};

    auto first = seq.render("test_pattern", 120.0, cmaj7, true);
    auto second = seq.render("test_pattern", 120.0, dm7, true);

    auto piano_notes = [](const std::vector<ScheduledNoteEvent>& events) {
        std::vector<std::uint8_t> notes;
        for (const auto& ev : events)
            if (ev.instrument_name == "piano") notes.push_back(ev.note);
        std::sort(notes.begin(), notes.end());
        return notes;
    };

    auto first_piano = piano_notes(first);
    auto second_piano = piano_notes(second);
    ASSERT_EQ(first_piano.size(), 2u);
    ASSERT_EQ(second_piano.size(), 2u);

    // Conduite des voix : chaque note du piano doit se déplacer d'un demi-ton
    // au plus entre les deux accords (pas de saut d'octave).
    for (std::size_t i = 0; i < first_piano.size(); ++i) {
        int diff = std::abs(static_cast<int>(second_piano[i]) - static_cast<int>(first_piano[i]));
        EXPECT_LE(diff, 1) << "mouvement trop grand pour la voix " << i;
    }
}

TEST(PatternSequencer, TempoDoubleDiviseLesDureesParDeux) {
    Style style = build_test_style();
    PatternSequencer seq120(style);
    PatternSequencer seq240(style);

    Chord cmaj7{0, ChordQuality::Maj7, 0, 1.0};
    auto events_120 = seq120.render("test_pattern", 120.0, cmaj7, true);
    auto events_240 = seq240.render("test_pattern", 240.0, cmaj7, true);

    ASSERT_EQ(events_120.size(), events_240.size());
    for (std::size_t i = 0; i < events_120.size(); ++i) {
        EXPECT_DOUBLE_EQ(events_240[i].start_ms, events_120[i].start_ms / 2.0);
        EXPECT_DOUBLE_EQ(events_240[i].duration_ms, events_120[i].duration_ms / 2.0);
    }
}

TEST(PatternSequencer, GroupeIncompatibleAvecLeVoicingLeveUneException) {
    Style style = build_test_style();
    // On casse volontairement le pattern piano : 3 notes simultanées pour un
    // voicing "shell_3_7" qui n'en produit que 2.
    style.patterns["test_pattern"].tracks.back().midi.notes.push_back({0, 960, 0, 67, 80});

    PatternSequencer seq(style);
    Chord cmaj7{0, ChordQuality::Maj7, 0, 1.0};
    EXPECT_THROW(seq.render("test_pattern", 120.0, cmaj7, true), std::runtime_error);
}

TEST(PatternSequencer, PatternInconnuLeveUneException) {
    Style style = build_test_style();
    PatternSequencer seq(style);
    Chord cmaj7{0, ChordQuality::Maj7, 0, 1.0};
    EXPECT_THROW(seq.render("pattern_qui_nexiste_pas", 120.0, cmaj7, true), std::runtime_error);
}

TEST(PatternSequencer, ReferenceChordManquantePourPisteChordRelativeLeveUneException) {
    Style style = build_test_style();
    style.patterns["test_pattern"].reference_chord.clear();

    PatternSequencer seq(style);
    Chord cmaj7{0, ChordQuality::Maj7, 0, 1.0};
    EXPECT_THROW(seq.render("test_pattern", 120.0, cmaj7, true), std::runtime_error);
}

TEST(PatternSequencer, TempoInvalideLeveUneException) {
    Style style = build_test_style();
    PatternSequencer seq(style);
    Chord cmaj7{0, ChordQuality::Maj7, 0, 1.0};
    EXPECT_THROW(seq.render("test_pattern", 0.0, cmaj7, true), std::invalid_argument);
    EXPECT_THROW(seq.render("test_pattern", -10.0, cmaj7, true), std::invalid_argument);
}

// --- Réglage de volume par instrument ---------------------------------------

TEST(PatternSequencer, VolumeParDefautEstUnEtNeChangeRien) {
    Style style = build_test_style();
    PatternSequencer seq(style);
    EXPECT_DOUBLE_EQ(seq.instrument_volume("bass"), 1.0);

    Chord cmaj7{0, ChordQuality::Maj7, 0, 1.0};
    auto events = seq.render("test_pattern", 120.0, cmaj7, true);
    for (const auto& ev : events) {
        if (ev.instrument_name != "bass") continue;
        EXPECT_TRUE(ev.velocity == 100 || ev.velocity == 90);  // vélocités d'origine du fixture
    }
}

TEST(PatternSequencer, VolumeReduitLaVelociteProportionnellement) {
    Style style = build_test_style();
    PatternSequencer seq(style);
    seq.set_instrument_volume("bass", 0.5);
    EXPECT_DOUBLE_EQ(seq.instrument_volume("bass"), 0.5);

    Chord cmaj7{0, ChordQuality::Maj7, 0, 1.0};
    auto events = seq.render("test_pattern", 120.0, cmaj7, true);
    for (const auto& ev : events) {
        if (ev.instrument_name != "bass") continue;
        EXPECT_TRUE(ev.velocity == 50 || ev.velocity == 45)
            << "velocite obtenue: " << static_cast<int>(ev.velocity);
    }
}

TEST(PatternSequencer, VolumeResteAudibleMemeATresBasNiveau) {
    // Un volume très faible ne doit jamais tomber à 0 (ce qui équivaudrait à
    // un Note Off en MIDI) -- pour couper un instrument, il faut le
    // désactiver via set_instrument_enabled, pas mettre volume=0.
    Style style = build_test_style();
    PatternSequencer seq(style);
    seq.set_instrument_volume("bass", 0.001);

    Chord cmaj7{0, ChordQuality::Maj7, 0, 1.0};
    auto events = seq.render("test_pattern", 120.0, cmaj7, true);
    for (const auto& ev : events) {
        if (ev.instrument_name != "bass") continue;
        EXPECT_GE(ev.velocity, 1);
    }
}

TEST(PatternSequencer, VolumeAmplifieResteBorneA127) {
    Style style = build_test_style();
    PatternSequencer seq(style);
    seq.set_instrument_volume("bass", 3.0);  // 100 * 3 = 300, doit être borné à 127

    Chord cmaj7{0, ChordQuality::Maj7, 0, 1.0};
    auto events = seq.render("test_pattern", 120.0, cmaj7, true);
    for (const auto& ev : events) {
        if (ev.instrument_name != "bass") continue;
        EXPECT_LE(ev.velocity, 127);
    }
}

TEST(PatternSequencer, VolumeNegatifLeveUneException) {
    Style style = build_test_style();
    PatternSequencer seq(style);
    EXPECT_THROW(seq.set_instrument_volume("bass", -0.1), std::invalid_argument);
}

TEST(PatternSequencer, VolumeNAffecteQueLInstrumentConcerne) {
    Style style = build_test_style();
    PatternSequencer seq(style);
    seq.set_instrument_volume("bass", 0.5);

    Chord cmaj7{0, ChordQuality::Maj7, 0, 1.0};
    auto events = seq.render("test_pattern", 120.0, cmaj7, true);
    for (const auto& ev : events) {
        if (ev.instrument_name == "drums") {
            EXPECT_TRUE(ev.velocity == 110 || ev.velocity == 70);  // inchangé
        }
    }
}

// --- Volume général (master) -------------------------------------------------

TEST(PatternSequencer, MasterVolumeParDefautEstUnEtNeChangeRien) {
    Style style = build_test_style();
    PatternSequencer seq(style);
    EXPECT_DOUBLE_EQ(seq.master_volume(), 1.0);
}

TEST(PatternSequencer, MasterVolumeAffecteTousLesInstruments) {
    Style style = build_test_style();
    PatternSequencer seq(style);
    seq.set_master_volume(0.5);
    EXPECT_DOUBLE_EQ(seq.master_volume(), 0.5);

    Chord cmaj7{0, ChordQuality::Maj7, 0, 1.0};
    auto events = seq.render("test_pattern", 120.0, cmaj7, true);
    for (const auto& ev : events) {
        if (ev.instrument_name == "bass") {
            EXPECT_TRUE(ev.velocity == 50 || ev.velocity == 45)
                << "velocite obtenue: " << static_cast<int>(ev.velocity);
        } else if (ev.instrument_name == "drums") {
            EXPECT_TRUE(ev.velocity == 55 || ev.velocity == 35)
                << "velocite obtenue: " << static_cast<int>(ev.velocity);
        }
    }
}

TEST(PatternSequencer, MasterVolumeEtVolumeInstrumentSeCombinent) {
    Style style = build_test_style();
    PatternSequencer seq(style);
    seq.set_instrument_volume("bass", 0.5);
    seq.set_master_volume(0.5);  // combine -> facteur effectif 0.25 sur bass

    Chord cmaj7{0, ChordQuality::Maj7, 0, 1.0};
    auto events = seq.render("test_pattern", 120.0, cmaj7, true);
    for (const auto& ev : events) {
        if (ev.instrument_name != "bass") continue;
        EXPECT_TRUE(ev.velocity == 25 || ev.velocity == 22 || ev.velocity == 23)
            << "velocite obtenue: " << static_cast<int>(ev.velocity);
    }
}

TEST(PatternSequencer, MasterVolumeNegatifLeveUneException) {
    Style style = build_test_style();
    PatternSequencer seq(style);
    EXPECT_THROW(seq.set_master_volume(-0.1), std::invalid_argument);
}

TEST(PatternSequencer, MasterVolumeResteAudibleMemeATresBasNiveau) {
    Style style = build_test_style();
    PatternSequencer seq(style);
    seq.set_master_volume(0.001);

    Chord cmaj7{0, ChordQuality::Maj7, 0, 1.0};
    auto events = seq.render("test_pattern", 120.0, cmaj7, true);
    for (const auto& ev : events) {
        EXPECT_GE(ev.velocity, 1);
    }
}
