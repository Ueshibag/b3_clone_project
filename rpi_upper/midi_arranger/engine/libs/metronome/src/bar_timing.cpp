#include "metronome/bar_timing.hpp"

#include <cmath>
#include <stdexcept>

namespace arranger::metronome {

std::chrono::steady_clock::time_point next_bar_boundary(
    std::chrono::steady_clock::time_point reference_start, double tempo_bpm, int beats_per_bar,
    std::chrono::steady_clock::time_point now) {
    if (tempo_bpm <= 0.0) {
        throw std::invalid_argument("next_bar_boundary: tempo_bpm doit être positif");
    }
    if (beats_per_bar <= 0) {
        throw std::invalid_argument("next_bar_boundary: beats_per_bar doit être positif");
    }
    if (now <= reference_start) return reference_start;

    const double ms_per_bar = (60000.0 / tempo_bpm) * beats_per_bar;
    const double elapsed_ms =
        std::chrono::duration<double, std::milli>(now - reference_start).count();
    const double bars_elapsed = elapsed_ms / ms_per_bar;
    const double next_bar_index = std::ceil(bars_elapsed);

    return reference_start + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                                  std::chrono::duration<double, std::milli>(next_bar_index * ms_per_bar));
}

int current_beat_index(std::chrono::steady_clock::time_point reference_start, double tempo_bpm,
                        int beats_per_bar, std::chrono::steady_clock::time_point now) {
    if (tempo_bpm <= 0.0) {
        throw std::invalid_argument("current_beat_index: tempo_bpm doit être positif");
    }
    if (beats_per_bar <= 0) {
        throw std::invalid_argument("current_beat_index: beats_per_bar doit être positif");
    }
    if (now <= reference_start) return 0;

    const double ms_per_beat = 60000.0 / tempo_bpm;
    const double elapsed_ms = std::chrono::duration<double, std::milli>(now - reference_start).count();
    const long long beats_elapsed = static_cast<long long>(elapsed_ms / ms_per_beat);

    return static_cast<int>(beats_elapsed % beats_per_bar);
}

}  // namespace arranger::metronome
