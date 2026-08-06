#include <gtest/gtest.h>

#include "audio_bridge/realtime_note_scheduler.hpp"

using namespace arranger::audio_bridge;
using arranger::midi_io::FakeMidiPort;
using arranger::pattern_sequencer::ScheduledNoteEvent;
using Clock = std::chrono::steady_clock;

namespace {

bool contains_note_on(const FakeMidiPort& port, std::uint8_t note) {
    for (const auto& ev : port.sent_events()) {
        if (ev.note == note && ev.is_note_on) return true;
    }
    return false;
}

bool contains_note_off(const FakeMidiPort& port, std::uint8_t note) {
    for (const auto& ev : port.sent_events()) {
        if (ev.note == note && !ev.is_note_on) return true;
    }
    return false;
}

}  // namespace

TEST(RealtimeNoteScheduler, NoteOnPuisNoteOffAuBonMomentReel) {
    FakeMidiPort port;
    RealtimeNoteScheduler scheduler(port);
    auto t0 = Clock::now();

    ScheduledNoteEvent ev{"bass", 1, 40, 100, 100.0, 200.0};  // on à +100ms, off à +300ms
    scheduler.enqueue_render({ev}, t0);

    scheduler.tick(t0 + std::chrono::milliseconds(50));
    EXPECT_FALSE(contains_note_on(port, 40));

    scheduler.tick(t0 + std::chrono::milliseconds(150));
    EXPECT_TRUE(contains_note_on(port, 40));
    EXPECT_FALSE(contains_note_off(port, 40));

    scheduler.tick(t0 + std::chrono::milliseconds(250));
    EXPECT_FALSE(contains_note_off(port, 40));  // pas encore atteint (300ms)

    scheduler.tick(t0 + std::chrono::milliseconds(350));
    EXPECT_TRUE(contains_note_off(port, 40));

    // Chaque événement n'est envoyé qu'une seule fois.
    int on_count = 0, off_count = 0;
    for (const auto& e : port.sent_events()) {
        if (e.note == 40 && e.is_note_on) ++on_count;
        if (e.note == 40 && !e.is_note_on) ++off_count;
    }
    EXPECT_EQ(on_count, 1);
    EXPECT_EQ(off_count, 1);
}

TEST(RealtimeNoteScheduler, RienNestEnvoyeAvantLheureProgrammee) {
    FakeMidiPort port;
    RealtimeNoteScheduler scheduler(port);
    auto t0 = Clock::now();

    scheduler.enqueue_render({ScheduledNoteEvent{"drums", 9, 36, 110, 500.0, 60.0}}, t0);
    scheduler.tick(t0);
    scheduler.tick(t0 + std::chrono::milliseconds(499));

    EXPECT_TRUE(port.sent_events().empty());
}

TEST(RealtimeNoteScheduler, DeuxEnqueueSuccessifsNePerdentAucunNoteOff) {
    // Simule deux cycles de rendu consécutifs (comportement normal) : le
    // Note Off du premier cycle doit toujours partir, même après que le
    // second cycle ait été mis en file.
    FakeMidiPort port;
    RealtimeNoteScheduler scheduler(port);
    auto t0 = Clock::now();

    // Cycle 1 : note à 40, on+0ms, off+900ms (tenue presque toute la mesure).
    scheduler.enqueue_render({ScheduledNoteEvent{"bass", 1, 40, 100, 0.0, 900.0}}, t0);

    // Cycle 2 commence 1000ms après le cycle 1 (mesure suivante), avec une
    // autre note.
    auto t1 = t0 + std::chrono::milliseconds(1000);
    scheduler.enqueue_render({ScheduledNoteEvent{"bass", 1, 43, 90, 0.0, 900.0}}, t1);

    scheduler.tick(t0 + std::chrono::milliseconds(50));
    EXPECT_TRUE(contains_note_on(port, 40));

    scheduler.tick(t0 + std::chrono::milliseconds(950));  // note 40 off (900ms), note 43 pas encore on
    EXPECT_TRUE(contains_note_off(port, 40));
    EXPECT_FALSE(contains_note_on(port, 43));

    scheduler.tick(t1 + std::chrono::milliseconds(50));
    EXPECT_TRUE(contains_note_on(port, 43));

    scheduler.tick(t1 + std::chrono::milliseconds(950));
    EXPECT_TRUE(contains_note_off(port, 43));
}

TEST(RealtimeNoteScheduler, AllNotesOffCoupeLesNotesActivesEtAnnuleLeReste) {
    FakeMidiPort port;
    RealtimeNoteScheduler scheduler(port);
    auto t0 = Clock::now();

    scheduler.enqueue_render(
        {ScheduledNoteEvent{"bass", 1, 40, 100, 0.0, 1000.0},
         ScheduledNoteEvent{"piano", 4, 64, 80, 2000.0, 500.0}},  // pas encore commencée
        t0);

    scheduler.tick(t0 + std::chrono::milliseconds(50));  // note 40 "on", note 64 pas encore
    ASSERT_TRUE(contains_note_on(port, 40));
    ASSERT_FALSE(contains_note_on(port, 64));

    scheduler.all_notes_off();

    // Note Off immédiat pour la note active (40).
    EXPECT_TRUE(contains_note_off(port, 40));
    // La note 64, jamais commencée, ne doit générer ni Note On ni Note Off.
    EXPECT_FALSE(contains_note_on(port, 64));
    EXPECT_FALSE(contains_note_off(port, 64));

    // Toute la file d'attente est annulée : ticker bien plus tard ne doit
    // plus rien envoyer.
    EXPECT_EQ(scheduler.pending_count(), 0u);
    std::size_t events_before = port.sent_events().size();
    scheduler.tick(t0 + std::chrono::milliseconds(5000));
    EXPECT_EQ(port.sent_events().size(), events_before);
}

TEST(RealtimeNoteScheduler, PendingCountDiminueAuFurEtAMesure) {
    FakeMidiPort port;
    RealtimeNoteScheduler scheduler(port);
    auto t0 = Clock::now();

    scheduler.enqueue_render({ScheduledNoteEvent{"bass", 1, 40, 100, 0.0, 100.0}}, t0);
    EXPECT_EQ(scheduler.pending_count(), 2u);  // un Note On + un Note Off en attente

    scheduler.tick(t0 + std::chrono::milliseconds(10));
    EXPECT_EQ(scheduler.pending_count(), 1u);  // Note On envoyé, Note Off restant

    scheduler.tick(t0 + std::chrono::milliseconds(200));
    EXPECT_EQ(scheduler.pending_count(), 0u);
}
