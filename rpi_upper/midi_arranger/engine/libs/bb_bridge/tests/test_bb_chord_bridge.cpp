#include <gtest/gtest.h>

#include "bb_bridge/bb_chord_bridge.hpp"

using namespace arranger;
using Clock = std::chrono::steady_clock;

namespace {

constexpr std::uint8_t kLower = 1, kUpper = 0, kMaster = 8;

void note_on(midi_io::FakeMidiPort& port, std::uint8_t channel, std::uint8_t note, Clock::time_point t) {
    port.enqueue_input({channel, note, 100, true, t});
}

chord_detector::ChordAnalyzer make_analyzer() {
    return chord_detector::ChordAnalyzer(chord_detector::ChordTemplateLibrary::built_in_default());
}

}  // namespace

TEST(BBChordBridge, RienEnvoyeAvantStabilisation) {
    midi_io::FakeMidiPort port;
    bb_bridge::BBChordBridge bridge(kLower, kUpper, kMaster, make_analyzer());

    auto t0 = Clock::now();
    note_on(port, kLower, 60, t0);
    note_on(port, kLower, 64, t0);
    note_on(port, kLower, 67, t0);

    bridge.tick(port, t0);
    EXPECT_TRUE(port.sent_events().empty());
}

TEST(BBChordBridge, AccordEnvoyeSurLeCanalMaitreApresStabilisation) {
    midi_io::FakeMidiPort port;
    bb_bridge::BBChordBridge bridge(kLower, kUpper, kMaster, make_analyzer());

    auto t0 = Clock::now();
    note_on(port, kLower, 60, t0);
    note_on(port, kLower, 64, t0);
    note_on(port, kLower, 67, t0);
    bridge.tick(port, t0);
    bridge.tick(port, t0 + std::chrono::milliseconds(50));

    ASSERT_FALSE(port.sent_events().empty());
    std::set<int> pitch_classes;
    for (const auto& ev : port.sent_events()) {
        EXPECT_EQ(ev.channel, kMaster);
        EXPECT_TRUE(ev.is_note_on);
        pitch_classes.insert(ev.note % 12);
    }
    EXPECT_TRUE(pitch_classes.count(0));  // Do
    EXPECT_TRUE(pitch_classes.count(4));  // Mi
    EXPECT_TRUE(pitch_classes.count(7));  // Sol
}

TEST(BBChordBridge, BasculeLowerVersUpperEteintAvantDeReallumer) {
    midi_io::FakeMidiPort port;
    bb_bridge::BBChordBridge bridge(kLower, kUpper, kMaster, make_analyzer());

    auto t0 = Clock::now();
    note_on(port, kLower, 60, t0);
    note_on(port, kLower, 64, t0);
    note_on(port, kLower, 67, t0);
    bridge.tick(port, t0 + std::chrono::milliseconds(50));
    const auto first_batch_size = port.sent_events().size();
    ASSERT_GT(first_batch_size, 0u);

    auto t1 = t0 + std::chrono::milliseconds(100);
    note_on(port, kUpper, 62, t1);
    note_on(port, kUpper, 65, t1);
    note_on(port, kUpper, 69, t1);
    bridge.tick(port, t1 + std::chrono::milliseconds(50));

    const auto& all_events = port.sent_events();
    ASSERT_GT(all_events.size(), first_batch_size);
    bool saw_note_on_after_batch = false;
    for (std::size_t i = first_batch_size; i < all_events.size(); ++i) {
        if (!all_events[i].is_note_on) {
            EXPECT_FALSE(saw_note_on_after_batch) << "note_off apres un note_on -- superposition d'accords";
        } else {
            saw_note_on_after_batch = true;
        }
    }
}

TEST(BBChordBridge, CanalPedalierIgnore) {
    midi_io::FakeMidiPort port;
    bb_bridge::BBChordBridge bridge(kLower, kUpper, kMaster, make_analyzer());

    auto t0 = Clock::now();
    note_on(port, /*channel=*/2, 36, t0);  // ni lower ni upper
    bridge.tick(port, t0 + std::chrono::milliseconds(50));

    EXPECT_TRUE(port.sent_events().empty());
}
