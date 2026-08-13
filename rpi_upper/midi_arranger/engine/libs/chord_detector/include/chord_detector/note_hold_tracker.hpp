#pragma once
#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include "chord_detector/chord.hpp"
#include "chord_detector/chord_analyzer.hpp"

namespace arranger::chord_detector {

// Événement émis lorsque l'état confirmé change : soit l'accord lui-même
// (root/quality/bass), soit son "état de tenue" (chord_held).
//
// `chord_held == true`  : des notes sont physiquement tenues (ou sustain_mode
//                         actif) -> tout l'accompagnement (y compris
//                         piano/guitare/cordes) peut jouer sur `chord`.
// `chord_held == false` : plus aucune note tenue et sustain_mode désactivé ->
//                         `chord` reste le dernier accord connu (batterie et
//                         basse continuent dessus), mais piano/guitare/cordes
//                         doivent être suspendus en aval (pattern_sequencer).
struct ChordChangedEvent {
    Chord chord;
    bool chord_held;
    std::chrono::steady_clock::time_point timestamp;
};

// Gère le temps réel : debounce (fenêtre de stabilisation), mode "accord
// figé" (sustain_mode). L'hystérésis anti-flickering entre accords
// harmoniquement ambigus est déléguée au bonus de continuité de
// ChordAnalyzer (on lui passe systématiquement l'accord courant) --
// pas de logique dupliquée ici.
//
// Reçoit les Note On/Off du clavier inférieur sous forme de vraies notes
// MIDI (0-127, le canal/instrument est filtré en amont par midi_io) : c'est
// nécessaire pour déterminer correctement quelle note est la plus grave
// (deux notes de classes de hauteur différentes mais dans des octaves
// inversées ne doivent pas tromper la détection de la basse).
class NoteHoldTracker {
public:
    explicit NoteHoldTracker(ChordAnalyzer analyzer,
                              std::chrono::milliseconds stabilization_window =
                                  std::chrono::milliseconds(40));

    void note_on(std::uint8_t midi_note, std::uint8_t velocity,
                 std::chrono::steady_clock::time_point timestamp);
    void note_off(std::uint8_t midi_note, std::chrono::steady_clock::time_point timestamp);

    void set_sustain_mode(bool enabled);  // piloté par OSC /arrangeur/chord_sustain
    [[nodiscard]] bool sustain_mode() const { return sustain_mode_; }

    // À appeler périodiquement (ou après chaque note_on/off) pour laisser
    // passer la fenêtre de stabilisation et récupérer un éventuel changement
    // confirmé (nouvel accord et/ou changement de chord_held).
    [[nodiscard]] std::optional<ChordChangedEvent> poll(std::chrono::steady_clock::time_point now);

    // Dernier accord confirmé (persiste même après relâchement des notes,
    // tant qu'aucun nouvel accord clair n'a été détecté).
    [[nodiscard]] const std::optional<Chord>& current_chord() const { return current_chord_; }

    // true si des notes sont physiquement tenues, ou si sustain_mode maintient
    // l'accord actif malgré le relâchement des notes.
    [[nodiscard]] bool is_chord_held() const { return chord_currently_held_; }

    // Horodatage de la dernière confirmation (changement d'accord OU
    // changement de chord_held) émise par ce tracker. Sert à départager les
    // deux claviers dans reconcile_chord() par fraîcheur plutôt que par
    // confiance brute -- utile notamment avec sustain_mode actif, où un
    // accord "gardé en mémoire" sur un clavier ne doit pas indéfiniment
    // masquer un accord fraîchement joué sur l'autre (voir dual_keyboard.cpp).
    // Vaut time_point{} (epoch) tant qu'aucune confirmation n'a jamais eu lieu.
    [[nodiscard]] std::chrono::steady_clock::time_point last_confirmed_at() const {
        return last_confirmed_at_;
    }

private:
    ChordAnalyzer analyzer_;
    std::chrono::milliseconds stabilization_window_;

    bool sustain_mode_ = false;
    std::optional<Chord> current_chord_;
    bool chord_currently_held_ = false;

    std::map<std::uint8_t, std::uint8_t> active_notes_;  // note MIDI -> vélocité
    std::chrono::steady_clock::time_point last_change_time_{};
    bool stabilized_since_last_change_ = true;
    std::chrono::steady_clock::time_point last_confirmed_at_{};
};

}  // namespace arranger::chord_detector
