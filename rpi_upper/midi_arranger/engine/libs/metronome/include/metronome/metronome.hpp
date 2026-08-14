#pragma once
#include <chrono>
#include <cstdint>
#include <optional>
#include <vector>

#include "midi_io/midi_event.hpp"

namespace arranger::metronome {

enum class Meter { ThreeFour, FourFour };

[[nodiscard]] int beats_per_bar(Meter meter);

// Génère les clics d'un métronome autonome (indépendant de l'arrangeur) :
// tempo et mesure réglables, 1er temps sonorisé différemment des autres
// ("toc-tic-tic-tic" en 4/4) -- deux notes MIDI percussion distinctes, pas
// seulement une différence de vélocité.
//
// Bornes de tempo [10,160] BPM (voir spec utilisateur) : set_tempo_bpm
// clampe silencieusement plutôt que de lever une exception, comme un
// potentiomètre physique qui bute en fin de course -- pas une erreur.
//
// Mutuellement exclusif avec l'arrangeur (voir docs/specs/) : cette classe
// ne connaît rien de transport_fsm/pattern_sequencer, c'est à l'appelant
// (engine/app) d'orchestrer le fait qu'un seul des deux tourne à la fois,
// et d'utiliser bar_timing::next_bar_boundary pour aligner la bascule.
class Metronome {
public:
    static constexpr double kMinTempoBpm = 10.0;
    static constexpr double kMaxTempoBpm = 160.0;
    static constexpr double kDefaultTempoBpm = 60.0;

    // Notes MIDI GM percussion (canal 9) utilisées pour le clic par défaut :
    // timbre différent entre le temps fort et les temps faibles. Choisies
    // pour leur caractère perçant (Cowbell/Side Stick, réputés pour "couper"
    // dans un mix) -- Claves/Hi Wood Block (les valeurs d'origine) sont des
    // sons d'accompagnement discrets dans la quasi-totalité des soundfonts
    // GM, insuffisants pour un métronome qu'on doit entendre en jouant (voir
    // bug rapporté : volume insuffisant même vélocité et Channel Volume au
    // maximum -- la nature du sample lui-même était en cause, pas le
    // volume). Personnalisables via --metronome-accent-note/
    // --metronome-regular-note (voir main.cpp) pour ajuster empiriquement
    // sans recompiler, le rendu réel dépendant de la soundfont chargée.
    static constexpr std::uint8_t kMidiChannel = 9;
    static constexpr std::uint8_t kAccentNote = 56;   // Cowbell
    static constexpr std::uint8_t kRegularNote = 37;  // Side Stick

    explicit Metronome(double initial_tempo_bpm = kDefaultTempoBpm,
                        std::uint8_t accent_note = kAccentNote,
                        std::uint8_t regular_note = kRegularNote);

    void set_tempo_bpm(double bpm);
    [[nodiscard]] double tempo_bpm() const { return tempo_bpm_; }

    // Change immédiatement (le décompte des temps repart à 0 -- pas de
    // tentative de préserver une position "musicalement cohérente" au
    // milieu d'un changement de mesure, ce cas d'usage n'a pas de sens).
    void set_meter(Meter meter);
    [[nodiscard]] Meter meter() const { return meter_; }

    // Démarre : le premier clic (temps fort) part exactement de
    // `bar_start_time` -- voir bar_timing::next_bar_boundary pour calculer
    // ce point lors d'une bascule depuis l'arrangeur, au même tempo.
    void start(std::chrono::steady_clock::time_point bar_start_time);

    // Arrête et renvoie un Note Off pour le clic actuellement actif, s'il y
    // en a un (évite une note "collée" si l'arrêt survient pendant la
    // résonance d'un clic).
    [[nodiscard]] std::optional<midi_io::MidiOutputEvent> stop();

    [[nodiscard]] bool is_running() const { return running_; }

    // Début de la mesure en cours (le dernier temps fort joué, ou le point de
    // départ si aucune mesure complète n'est encore passée) -- sert de
    // référence à bar_timing::next_bar_boundary lors d'une bascule vers
    // l'arrangeur, pour repartir sur le même alignement de mesure.
    [[nodiscard]] std::chrono::steady_clock::time_point bar_reference_time() const {
        return bar_reference_time_;
    }

    // Renvoie tous les clics (Note Off du précédent + Note On du nouveau)
    // dont l'heure est arrivée depuis le dernier appel. Vide si à l'arrêt.
    [[nodiscard]] std::vector<midi_io::MidiOutputEvent> tick(std::chrono::steady_clock::time_point now);

private:
    double tempo_bpm_;
    std::uint8_t accent_note_;
    std::uint8_t regular_note_;
    Meter meter_ = Meter::FourFour;
    bool running_ = false;
    int current_beat_ = 0;
    std::chrono::steady_clock::time_point next_click_time_{};

    bool has_active_note_ = false;
    std::uint8_t active_note_ = 0;
    std::chrono::steady_clock::time_point bar_reference_time_{};
};

}  // namespace arranger::metronome
