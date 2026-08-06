#include <gtest/gtest.h>

#include <algorithm>
#include <set>

#include "humanize_engine/humanize_engine.hpp"

using namespace arranger::humanize_engine;
using arranger::pattern_sequencer::ScheduledNoteEvent;
using arranger::style_library::HumanizeParams;

namespace {

ScheduledNoteEvent make_event(std::string instrument, std::uint8_t note, std::uint8_t velocity,
                               double start_ms, double duration_ms = 100.0, std::uint8_t channel = 0) {
    return ScheduledNoteEvent{std::move(instrument), channel, note, velocity, start_ms, duration_ms};
}

}  // namespace

TEST(HumanizeEngine, TimingEtVelociteRestentDansLesBornesSurDeNombreuxTirages) {
    HumanizeEngine engine(/*seed=*/42);

    HumanizeParams params;
    params.timing_jitter_ms_min = -10.0;
    params.timing_jitter_ms_max = 8.0;
    params.velocity_jitter_min = -5.0;
    params.velocity_jitter_max = 5.0;

    std::map<std::string, HumanizeParams> table{{"bass", params}};

    std::set<double> observed_starts;
    std::set<int> observed_velocities;

    constexpr int kTrials = 2000;
    for (int i = 0; i < kTrials; ++i) {
        auto input = std::vector<ScheduledNoteEvent>{make_event("bass", 40, 100, 500.0)};
        auto output = engine.humanize(input, table);
        ASSERT_EQ(output.size(), 1u);

        EXPECT_GE(output[0].start_ms, 500.0 - 10.0);
        EXPECT_LE(output[0].start_ms, 500.0 + 8.0);
        EXPECT_GE(output[0].velocity, 95);
        EXPECT_LE(output[0].velocity, 105);

        observed_starts.insert(output[0].start_ms);
        observed_velocities.insert(output[0].velocity);
    }

    // Preuve que le tirage est réellement aléatoire, pas une constante.
    EXPECT_GT(observed_starts.size(), 10u);
    EXPECT_GT(observed_velocities.size(), 2u);
}

TEST(HumanizeEngine, VelociteResteBorneeMemeAvecUnJitterExtreme) {
    HumanizeEngine engine(7);
    HumanizeParams params;
    params.velocity_jitter_min = -1000.0;
    params.velocity_jitter_max = 1000.0;
    std::map<std::string, HumanizeParams> table{{"drums", params}};

    for (int i = 0; i < 500; ++i) {
        auto input = std::vector<ScheduledNoteEvent>{make_event("drums", 36, 100, 0.0)};
        auto output = engine.humanize(input, table);
        EXPECT_GE(output[0].velocity, 1);
        EXPECT_LE(output[0].velocity, 127);
    }
}

TEST(HumanizeEngine, StrumSpreadEtaleLesNotesSimultaneesParHauteurCroissante) {
    HumanizeEngine engine(1);
    HumanizeParams params;  // pas de jitter, pour isoler l'effet du strum
    params.extra["strum_spread_ms"] = {5.0, 15.0};
    std::map<std::string, HumanizeParams> table{{"guitar", params}};

    // 3 notes d'un même accord, toutes à start_ms=100.
    std::vector<ScheduledNoteEvent> input = {
        make_event("guitar", 67, 90, 100.0),  // la plus aiguë, écrite en premier
        make_event("guitar", 60, 90, 100.0),  // la plus grave
        make_event("guitar", 64, 90, 100.0),  // médiane
    };

    auto output = engine.humanize(input, table);
    ASSERT_EQ(output.size(), 3u);

    // Retrouve chaque note par sa hauteur (l'ordre de sortie est trié par start_ms).
    auto find_note = [&](std::uint8_t note) {
        return std::find_if(output.begin(), output.end(),
                             [&](const ScheduledNoteEvent& e) { return e.note == note; });
    };
    auto low = find_note(60), mid = find_note(64), high = find_note(67);
    ASSERT_NE(low, output.end());
    ASSERT_NE(mid, output.end());
    ASSERT_NE(high, output.end());

    // La plus grave part en premier (aucun décalage), puis la médiane, puis
    // la plus aiguë, chacune décalée par rapport à la précédente.
    EXPECT_DOUBLE_EQ(low->start_ms, 100.0);
    EXPECT_GT(mid->start_ms, low->start_ms);
    EXPECT_GT(high->start_ms, mid->start_ms);
    EXPECT_LE(mid->start_ms - low->start_ms, 15.0);
    EXPECT_GE(mid->start_ms - low->start_ms, 5.0);
}

TEST(HumanizeEngine, GhostNoteAjouteeAvecProbabiliteUn) {
    HumanizeEngine engine(3);
    HumanizeParams params;
    params.extra["ghost_note_probability"] = {1.0};
    std::map<std::string, HumanizeParams> table{{"bass", params}};

    auto input = std::vector<ScheduledNoteEvent>{make_event("bass", 40, 100, 500.0, 400.0)};
    auto output = engine.humanize(input, table);

    ASSERT_EQ(output.size(), 2u);  // note principale + note fantôme
    // La note fantôme est la première (start_ms le plus petit après tri).
    EXPECT_EQ(output[0].note, 40);
    EXPECT_LT(output[0].velocity, output[1].velocity);
    EXPECT_LT(output[0].start_ms, output[1].start_ms);
    EXPECT_LE(output[1].start_ms - output[0].start_ms, 60.0);
    EXPECT_GE(output[1].start_ms - output[0].start_ms, 20.0);
}

TEST(HumanizeEngine, HihatOpenAllongeLaDureeAvecProbabiliteUn) {
    HumanizeEngine engine(9);
    HumanizeParams params;
    params.extra["hihat_open_probability"] = {1.0};
    std::map<std::string, HumanizeParams> table{{"drums", params}};

    auto input = std::vector<ScheduledNoteEvent>{make_event("drums", 42, 80, 0.0, 50.0)};
    auto output = engine.humanize(input, table);

    ASSERT_EQ(output.size(), 1u);
    EXPECT_DOUBLE_EQ(output[0].duration_ms, 150.0);  // 50 * 3.0
}

TEST(HumanizeEngine, ProbabiliteNulleNeDeclencheJamaisSurDeNombreuxTirages) {
    HumanizeEngine engine(11);
    HumanizeParams params;
    params.extra["ghost_note_probability"] = {0.0};
    params.extra["hihat_open_probability"] = {0.0};
    std::map<std::string, HumanizeParams> table{{"bass", params}};

    for (int i = 0; i < 500; ++i) {
        auto input = std::vector<ScheduledNoteEvent>{make_event("bass", 40, 100, 0.0, 50.0)};
        auto output = engine.humanize(input, table);
        ASSERT_EQ(output.size(), 1u);
        EXPECT_DOUBLE_EQ(output[0].duration_ms, 50.0);
    }
}

TEST(HumanizeEngine, InstrumentSansParametresResteInchange) {
    HumanizeEngine engine(5);
    std::map<std::string, HumanizeParams> table;  // vide : "strings" n'y figure pas

    auto input = std::vector<ScheduledNoteEvent>{make_event("strings", 60, 90, 250.0, 800.0)};
    auto output = engine.humanize(input, table);

    ASSERT_EQ(output.size(), 1u);
    EXPECT_EQ(output[0].note, 60);
    EXPECT_EQ(output[0].velocity, 90);
    EXPECT_DOUBLE_EQ(output[0].start_ms, 250.0);
    EXPECT_DOUBLE_EQ(output[0].duration_ms, 800.0);
}
