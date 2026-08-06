#pragma once
#include <cstdint>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "pattern_sequencer/pattern_sequencer.hpp"
#include "style_library/style.hpp"

namespace arranger::humanize_engine {

using pattern_sequencer::ScheduledNoteEvent;
using style_library::HumanizeParams;

// Applique les paramètres d'humanisation (voir style_library::HumanizeParams)
// à un flux d'événements déjà rendu par pattern_sequencer::PatternSequencer.
// Volontairement séparé de PatternSequencer (voir sa documentation) : celui-ci
// produit un rendu idéalisé et déterministe, HumanizeEngine y ajoute
// l'imperfection humaine en aval.
//
// Conventions/simplifications assumées pour cette première itération
// (ajustables par oreille, voir docs/specs/) :
//   - `timing_jitter_ms` et `velocity_jitter` (universels) : appliqués à
//     TOUTES les notes de l'instrument concerné.
//   - `strum_spread_ms` (ex. guitare) : les notes d'un même instrument
//     partageant exactement le même `start_ms` (un "hit" d'accord) sont
//     étalées dans le temps par ordre de hauteur croissante, comme un
//     gratté de guitare -- pas de saut, pas de recouvrement.
//   - `ghost_note_probability` / `ghost_snare_probability` : ajoute, avec la
//     probabilité donnée, une note "fantôme" discrète juste avant la note
//     principale (même hauteur, vélocité très réduite, durée courte).
//   - `hihat_open_probability` : allonge la durée de la note avec la
//     probabilité donnée (simplification : plutôt que de changer de note
//     MIDI vers un charleston ouvert, ce qui nécessiterait de connaître la
//     table de percussion General MIDI -- hors de portée de ce module).
//     Une évolution future pourrait ajouter un tag par note dans
//     style_library::TrackRoles pour cibler précisément le charleston.
class HumanizeEngine {
public:
    explicit HumanizeEngine(std::uint64_t seed = std::random_device{}());

    // `humanize_params_by_instrument` : pour l'appel de rendu concerné, les
    // paramètres d'humanisation de chaque piste (typiquement extraits de
    // Pattern::tracks[i].roles.humanize pour le pattern qui vient d'être
    // rendu). Les instruments absents de cette table ne sont pas modifiés.
    [[nodiscard]] std::vector<ScheduledNoteEvent> humanize(
        const std::vector<ScheduledNoteEvent>& events,
        const std::map<std::string, HumanizeParams>& humanize_params_by_instrument);

private:
    std::mt19937_64 rng_;

    double uniform(double min, double max);
    bool roll_probability(double probability);
};

}  // namespace arranger::humanize_engine
