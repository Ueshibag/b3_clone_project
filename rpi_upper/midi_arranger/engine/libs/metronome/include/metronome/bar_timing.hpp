#pragma once
#include <chrono>

namespace arranger::metronome {

// Calcule le prochain début de mesure (>= now), à partir d'un point de
// référence connu (ex. l'instant où le pattern actuellement en cours a
// commencé à jouer), du tempo et du nombre de temps par mesure.
//
// Fonction pure, indépendante de tout état -- utilisée pour aligner une
// bascule arrangeur<->métronome sur un début de mesure plutôt que de couper
// en plein milieu (voir la décision utilisateur dans docs/specs/).
//
// Si `now` est déjà exactement sur un début de mesure (ou avant
// `reference_start`), renvoie ce point directement -- pas d'attente inutile.
[[nodiscard]] std::chrono::steady_clock::time_point next_bar_boundary(
    std::chrono::steady_clock::time_point reference_start, double tempo_bpm, int beats_per_bar,
    std::chrono::steady_clock::time_point now);

// Calcule l'index du temps courant dans la mesure (0-based : 0 = temps fort,
// 1..beats_per_bar-1 = temps faibles), à partir du même point de référence
// que next_bar_boundary.
//
// Fonction pure -- utilisée pour piloter les 4 LEDs de battement du
// dashboard aussi bien en mode arrangeur (référence = début du pattern en
// cours de lecture) qu'en mode métronome (référence = début de la mesure
// courante du Metronome, voir Metronome::bar_reference_time()) : les deux
// modes partagent le même calcul, pas de logique dupliquée.
//
// Si `now` est antérieur à `reference_start`, renvoie 0.
[[nodiscard]] int current_beat_index(std::chrono::steady_clock::time_point reference_start,
                                      double tempo_bpm, int beats_per_bar,
                                      std::chrono::steady_clock::time_point now);

}  // namespace arranger::metronome
