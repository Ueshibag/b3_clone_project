#include "humanize_engine/humanize_engine.hpp"

#include <algorithm>
#include <map>
#include <optional>

namespace arranger::humanize_engine {

namespace {

std::optional<std::vector<double>> find_extra(const HumanizeParams& params, const std::string& key) {
    auto it = params.extra.find(key);
    if (it == params.extra.end()) return std::nullopt;
    return it->second;
}

// Cherche la première clé présente parmi plusieurs alias possibles (ex.
// "ghost_note_probability" côté basse, "ghost_snare_probability" côté
// batterie -- même mécanique, noms différents selon l'instrument).
std::optional<double> find_probability(const HumanizeParams& params,
                                        const std::vector<std::string>& keys) {
    for (const auto& key : keys) {
        if (auto values = find_extra(params, key); values && !values->empty()) {
            return values->front();
        }
    }
    return std::nullopt;
}

std::uint8_t clamp_velocity(double v) {
    return static_cast<std::uint8_t>(std::clamp(v, 1.0, 127.0));
}

}  // namespace

HumanizeEngine::HumanizeEngine(std::uint64_t seed) : rng_(seed) {}

double HumanizeEngine::uniform(double min, double max) {
    if (min > max) std::swap(min, max);
    if (min == max) return min;
    std::uniform_real_distribution<double> dist(min, max);
    return dist(rng_);
}

bool HumanizeEngine::roll_probability(double probability) {
    std::uniform_real_distribution<double> dist(0.0, 1.0);
    return dist(rng_) < probability;
}

std::vector<ScheduledNoteEvent> HumanizeEngine::humanize(
    const std::vector<ScheduledNoteEvent>& events,
    const std::map<std::string, HumanizeParams>& humanize_params_by_instrument) {
    // Regroupe les événements par instrument, en conservant leur ordre relatif.
    std::map<std::string, std::vector<ScheduledNoteEvent>> by_instrument;
    for (const auto& ev : events) by_instrument[ev.instrument_name].push_back(ev);

    std::vector<ScheduledNoteEvent> result;
    result.reserve(events.size());

    for (auto& [instrument_name, instrument_events] : by_instrument) {
        auto params_it = humanize_params_by_instrument.find(instrument_name);
        if (params_it == humanize_params_by_instrument.end()) {
            // Pas de paramètres d'humanisation pour cet instrument : passe-plat.
            for (const auto& ev : instrument_events) result.push_back(ev);
            continue;
        }
        const HumanizeParams& params = params_it->second;

        // --- Étape 1 : gratté (strum_spread_ms) sur les notes exactement
        // simultanées (un "hit" d'accord), avant tout autre traitement.
        if (auto spread = find_extra(params, "strum_spread_ms"); spread && spread->size() == 2) {
            std::map<double, std::vector<std::size_t>> groups_by_start;
            for (std::size_t i = 0; i < instrument_events.size(); ++i) {
                groups_by_start[instrument_events[i].start_ms].push_back(i);
            }
            for (auto& [start_ms, indices] : groups_by_start) {
                (void)start_ms;
                if (indices.size() < 2) continue;
                std::sort(indices.begin(), indices.end(), [&](std::size_t a, std::size_t b) {
                    return instrument_events[a].note < instrument_events[b].note;
                });
                double cumulative_offset = 0.0;
                for (std::size_t k = 1; k < indices.size(); ++k) {
                    cumulative_offset += uniform((*spread)[0], (*spread)[1]);
                    instrument_events[indices[k]].start_ms += cumulative_offset;
                }
            }
        }

        // --- Étape 2 : jitter universel de timing/vélocité sur chaque note.
        for (auto& ev : instrument_events) {
            ev.start_ms =
                std::max(0.0, ev.start_ms + uniform(params.timing_jitter_ms_min, params.timing_jitter_ms_max));
            ev.velocity = clamp_velocity(static_cast<double>(ev.velocity) +
                                          uniform(params.velocity_jitter_min, params.velocity_jitter_max));
        }

        // --- Étape 3 : charleston ouvert (allonge la durée, simplification
        // documentée dans le header -- pas de changement de note MIDI).
        if (auto hihat_prob = find_probability(params, {"hihat_open_probability"})) {
            for (auto& ev : instrument_events) {
                if (roll_probability(*hihat_prob)) ev.duration_ms *= 3.0;
            }
        }

        // --- Étape 4 : notes fantômes (ghost notes), ajoutées juste avant
        // la note principale, une fois son horodatage final connu.
        std::vector<ScheduledNoteEvent> ghost_notes;
        if (auto ghost_prob =
                find_probability(params, {"ghost_note_probability", "ghost_snare_probability"})) {
            for (const auto& ev : instrument_events) {
                if (!roll_probability(*ghost_prob)) continue;
                ScheduledNoteEvent ghost = ev;
                ghost.velocity = clamp_velocity(static_cast<double>(ev.velocity) * 0.3);
                ghost.duration_ms = std::min(25.0, ev.duration_ms * 0.3);
                ghost.start_ms = std::max(0.0, ev.start_ms - uniform(20.0, 60.0));
                ghost_notes.push_back(ghost);
            }
        }

        for (const auto& ev : instrument_events) result.push_back(ev);
        for (const auto& ev : ghost_notes) result.push_back(ev);
    }

    std::stable_sort(result.begin(), result.end(),
                      [](const ScheduledNoteEvent& a, const ScheduledNoteEvent& b) {
                          return a.start_ms < b.start_ms;
                      });

    return result;
}

}  // namespace arranger::humanize_engine
