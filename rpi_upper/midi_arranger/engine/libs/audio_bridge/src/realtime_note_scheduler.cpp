#include "audio_bridge/realtime_note_scheduler.hpp"

namespace arranger::audio_bridge {

RealtimeNoteScheduler::RealtimeNoteScheduler(midi_io::MidiPort& port) : port_(port) {}

void RealtimeNoteScheduler::enqueue_render(
    const std::vector<pattern_sequencer::ScheduledNoteEvent>& events,
    std::chrono::steady_clock::time_point loop_start) {
    for (const auto& ev : events) {
        const auto note_on_time =
            loop_start + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                             std::chrono::duration<double, std::milli>(ev.start_ms));
        const auto note_off_time =
            loop_start + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                             std::chrono::duration<double, std::milli>(ev.start_ms + ev.duration_ms));

        queue_.emplace(note_on_time,
                        midi_io::MidiOutputEvent{ev.channel, ev.note, ev.velocity, true});
        queue_.emplace(note_off_time, midi_io::MidiOutputEvent{ev.channel, ev.note, 0, false});
    }
}

void RealtimeNoteScheduler::tick(std::chrono::steady_clock::time_point now) {
    auto it = queue_.begin();
    while (it != queue_.end() && it->first <= now) {
        const midi_io::MidiOutputEvent& event = it->second;
        port_.send_output(event);

        const auto key = std::make_pair(event.channel, event.note);
        if (event.is_note_on) {
            currently_on_.insert(key);
        } else {
            currently_on_.erase(key);
        }

        it = queue_.erase(it);
    }
}

void RealtimeNoteScheduler::all_notes_off() {
    for (const auto& [channel, note] : currently_on_) {
        port_.send_output(midi_io::MidiOutputEvent{channel, note, 0, false});
    }
    currently_on_.clear();
    queue_.clear();
}

}  // namespace arranger::audio_bridge
