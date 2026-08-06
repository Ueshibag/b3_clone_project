#include <gtest/gtest.h>

#include "midi_io/event_conversion.hpp"

using namespace arranger::midi_io;
using arranger::pattern_sequencer::ScheduledNoteEvent;

TEST(EventConversion, ToNoteOnPreserveChannelNoteEtVelocite) {
    ScheduledNoteEvent ev{"bass", 1, 40, 100, 500.0, 250.0};
    MidiOutputEvent out = to_note_on(ev);
    EXPECT_EQ(out.channel, 1);
    EXPECT_EQ(out.note, 40);
    EXPECT_EQ(out.velocity, 100);
    EXPECT_TRUE(out.is_note_on);
}

TEST(EventConversion, ToNoteOffAVelociteNulle) {
    ScheduledNoteEvent ev{"bass", 1, 40, 100, 500.0, 250.0};
    MidiOutputEvent out = to_note_off(ev);
    EXPECT_EQ(out.channel, 1);
    EXPECT_EQ(out.note, 40);
    EXPECT_EQ(out.velocity, 0);
    EXPECT_FALSE(out.is_note_on);
}
