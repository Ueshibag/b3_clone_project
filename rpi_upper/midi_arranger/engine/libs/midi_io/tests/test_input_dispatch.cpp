#include <gtest/gtest.h>

#include "midi_io/input_dispatch.hpp"

using namespace arranger::midi_io;
using namespace arranger::chord_detector;
using Clock = std::chrono::steady_clock;

namespace {

MidiInputEvent make_event(std::uint8_t channel, std::uint8_t note, bool is_on,
                           Clock::time_point ts) {
    return MidiInputEvent{channel, note, 100, is_on, ts};
}

}  // namespace

TEST(DispatchInputEvent, CanalLowerAlimenteLeTracker) {
    NoteHoldTracker tracker{ChordAnalyzer(ChordTemplateLibrary::built_in_default()),
                            std::chrono::milliseconds(10)};
    auto t0 = Clock::now();

    // Canal 1 = "Lower" dans cet exemple.
    dispatch_input_event(make_event(1, 60, true, t0), /*lower_channel=*/1, tracker);
    dispatch_input_event(make_event(1, 64, true, t0), 1, tracker);
    dispatch_input_event(make_event(1, 67, true, t0), 1, tracker);

    auto ev = tracker.poll(t0 + std::chrono::milliseconds(15));
    ASSERT_TRUE(ev.has_value());
    EXPECT_EQ(ev->chord.root, 0);
    EXPECT_EQ(ev->chord.quality, ChordQuality::Maj);
}

TEST(DispatchInputEvent, CanalUpperEtPedalierIgnores) {
    NoteHoldTracker tracker{ChordAnalyzer(ChordTemplateLibrary::built_in_default()),
                            std::chrono::milliseconds(10)};
    auto t0 = Clock::now();

    // Canal 0 = "Upper" (va directement à setBfree, ne doit pas influencer
    // le détecteur d'accords), canal 2 = pédalier (exclu par décision).
    dispatch_input_event(make_event(0, 72, true, t0), /*lower_channel=*/1, tracker);
    dispatch_input_event(make_event(2, 36, true, t0), /*lower_channel=*/1, tracker);

    auto ev = tracker.poll(t0 + std::chrono::milliseconds(15));
    EXPECT_FALSE(ev.has_value());
    EXPECT_FALSE(tracker.current_chord().has_value());
}

TEST(DispatchInputEvent, NoteOffEstTransmisAuTracker) {
    NoteHoldTracker tracker{ChordAnalyzer(ChordTemplateLibrary::built_in_default()),
                            std::chrono::milliseconds(10)};
    auto t0 = Clock::now();

    dispatch_input_event(make_event(1, 60, true, t0), 1, tracker);
    dispatch_input_event(make_event(1, 64, true, t0), 1, tracker);
    dispatch_input_event(make_event(1, 67, true, t0), 1, tracker);
    (void)tracker.poll(t0 + std::chrono::milliseconds(15));  // confirme C maj

    auto t1 = t0 + std::chrono::milliseconds(20);
    dispatch_input_event(make_event(1, 60, false, t1), 1, tracker);
    dispatch_input_event(make_event(1, 64, false, t1), 1, tracker);
    dispatch_input_event(make_event(1, 67, false, t1), 1, tracker);

    auto ev = tracker.poll(t1 + std::chrono::milliseconds(15));
    ASSERT_TRUE(ev.has_value());
    EXPECT_FALSE(ev->chord_held);  // sustain_mode par défaut désactivé
}
