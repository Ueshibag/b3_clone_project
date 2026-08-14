#include <gtest/gtest.h>

#include "midi_io/midi_port.hpp"

using namespace arranger::midi_io;

TEST(FakeMidiPort, PollInputRenvoieLesEvenementsEnqueuesDansLOrdre) {
    FakeMidiPort port;
    port.enqueue_input(MidiInputEvent{1, 60, 100, true, std::chrono::steady_clock::now()});
    port.enqueue_input(MidiInputEvent{1, 64, 90, true, std::chrono::steady_clock::now()});

    auto first = port.poll_input();
    ASSERT_TRUE(first.has_value());
    EXPECT_EQ(first->note, 60);

    auto second = port.poll_input();
    ASSERT_TRUE(second.has_value());
    EXPECT_EQ(second->note, 64);

    EXPECT_FALSE(port.poll_input().has_value());
}

TEST(FakeMidiPort, SendOutputEnregistreLesEvenementsEnvoyes) {
    FakeMidiPort port;
    port.send_output(MidiOutputEvent{2, 36, 110, true});
    port.send_output(MidiOutputEvent{2, 36, 0, false});

    ASSERT_EQ(port.sent_events().size(), 2u);
    EXPECT_TRUE(port.sent_events()[0].is_note_on);
    EXPECT_FALSE(port.sent_events()[1].is_note_on);
}

TEST(FakeMidiPort, SendControlChangeEnregistreLesEvenementsEnvoyes) {
    FakeMidiPort port;
    port.send_control_change(9, 7, 127);  // Channel Volume max sur le canal percussion

    ASSERT_EQ(port.sent_control_changes().size(), 1u);
    EXPECT_EQ(port.sent_control_changes()[0].channel, 9);
    EXPECT_EQ(port.sent_control_changes()[0].controller, 7);
    EXPECT_EQ(port.sent_control_changes()[0].value, 127);
}
