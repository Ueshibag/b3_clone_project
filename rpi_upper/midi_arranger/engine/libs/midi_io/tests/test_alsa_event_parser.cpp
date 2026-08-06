#include <gtest/gtest.h>

#include "midi_io/alsa_event_parser.hpp"

using namespace arranger::midi_io;
using Clock = std::chrono::steady_clock;

namespace {

snd_seq_event_t make_note_event(snd_seq_event_type_t type, std::uint8_t channel, std::uint8_t note,
                                 std::uint8_t velocity) {
    snd_seq_event_t ev;
    snd_seq_ev_clear(&ev);
    ev.type = type;
    ev.data.note.channel = channel;
    ev.data.note.note = note;
    ev.data.note.velocity = velocity;
    return ev;
}

}  // namespace

TEST(ParseAlsaEvent, NoteOnDevientMidiInputEvent) {
    auto ev = make_note_event(SND_SEQ_EVENT_NOTEON, 3, 60, 100);
    auto now = Clock::now();

    auto result = parse_alsa_event(ev, now);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->channel, 3);
    EXPECT_EQ(result->note, 60);
    EXPECT_EQ(result->velocity, 100);
    EXPECT_TRUE(result->is_note_on);
    EXPECT_EQ(result->timestamp, now);
}

TEST(ParseAlsaEvent, NoteOffDevientMidiInputEvent) {
    auto ev = make_note_event(SND_SEQ_EVENT_NOTEOFF, 2, 64, 0);
    auto result = parse_alsa_event(ev, Clock::now());
    ASSERT_TRUE(result.has_value());
    EXPECT_FALSE(result->is_note_on);
}

TEST(ParseAlsaEvent, NoteOnVelociteZeroEquivautANoteOff) {
    // Convention MIDI standard, largement utilisée pour économiser des octets.
    auto ev = make_note_event(SND_SEQ_EVENT_NOTEON, 3, 60, 0);
    auto result = parse_alsa_event(ev, Clock::now());
    ASSERT_TRUE(result.has_value());
    EXPECT_FALSE(result->is_note_on);
}

TEST(ParseAlsaEvent, EvenementNonNoteEstIgnore) {
    snd_seq_event_t ev;
    snd_seq_ev_clear(&ev);
    ev.type = SND_SEQ_EVENT_CONTROLLER;  // ex. control change, hors périmètre
    auto result = parse_alsa_event(ev, Clock::now());
    EXPECT_FALSE(result.has_value());
}
