#pragma once
#include <deque>
#include <optional>
#include <vector>

#include "midi_io/midi_event.hpp"

namespace arranger::midi_io {

// Interface abstraite d'un port MIDI temps réel : un point d'entrée (notes
// reçues) et un point de sortie (notes à émettre). Permet à tout code appelant
// (dans engine/app) d'être écrit et testé contre cette interface plutôt que
// contre l'implémentation ALSA concrète -- voir AlsaSequencerPort pour le
// vrai matériel, et FakeMidiPort ci-dessous pour les tests.
class MidiPort {
public:
    virtual ~MidiPort() = default;

    // Non bloquant : renvoie l'événement suivant s'il y en a un en attente,
    // std::nullopt sinon. À appeler en boucle par le driver temps réel.
    [[nodiscard]] virtual std::optional<MidiInputEvent> poll_input() = 0;

    // Émet un événement immédiatement.
    virtual void send_output(const MidiOutputEvent& event) = 0;

    // Envoie un Program Change sur le canal donné -- typiquement au
    // changement de style, pour configurer le programme/preset de chaque
    // instrument (voir style_library::InstrumentConfig::program et
    // audio_bridge::configure_instruments).
    virtual void send_program_change(std::uint8_t channel, std::uint8_t program) = 0;

    // Envoie un Control Change générique (controller/value 0-127) sur le
    // canal donné -- utilisé notamment pour forcer le Channel Volume (CC7)
    // à son maximum sur des canaux dont le volume "logique" est piloté
    // ailleurs (vélocité des notes, voir Metronome/PatternSequencer), pour
    // ne jamais dépendre silencieusement de la valeur par défaut GM (100,
    // pas 127) comme plafond invisible -- voir main.cpp, démarrage du mode
    // Metronome.
    virtual void send_control_change(std::uint8_t channel, std::uint8_t controller, std::uint8_t value) = 0;
};

// Implémentation factice, entièrement en mémoire : les tests y déposent des
// événements d'entrée à l'avance (enqueue_input) et inspectent les
// événements de sortie envoyés (sent_events, sent_program_changes) --
// aucune dépendance à ALSA ni à du matériel réel.
class FakeMidiPort : public MidiPort {
public:
    void enqueue_input(const MidiInputEvent& event) { pending_input_.push_back(event); }

    [[nodiscard]] std::optional<MidiInputEvent> poll_input() override {
        if (pending_input_.empty()) return std::nullopt;
        MidiInputEvent event = pending_input_.front();
        pending_input_.pop_front();
        return event;
    }

    void send_output(const MidiOutputEvent& event) override { sent_events_.push_back(event); }

    void send_program_change(std::uint8_t channel, std::uint8_t program) override {
        sent_program_changes_.push_back({channel, program});
    }

    void send_control_change(std::uint8_t channel, std::uint8_t controller, std::uint8_t value) override {
        sent_control_changes_.push_back({channel, controller, value});
    }

    [[nodiscard]] const std::vector<MidiOutputEvent>& sent_events() const { return sent_events_; }

    struct ProgramChangeRecord {
        std::uint8_t channel;
        std::uint8_t program;
    };
    [[nodiscard]] const std::vector<ProgramChangeRecord>& sent_program_changes() const {
        return sent_program_changes_;
    }

    struct ControlChangeRecord {
        std::uint8_t channel;
        std::uint8_t controller;
        std::uint8_t value;
    };
    [[nodiscard]] const std::vector<ControlChangeRecord>& sent_control_changes() const {
        return sent_control_changes_;
    }

private:
    std::deque<MidiInputEvent> pending_input_;
    std::vector<MidiOutputEvent> sent_events_;
    std::vector<ProgramChangeRecord> sent_program_changes_;
    std::vector<ControlChangeRecord> sent_control_changes_;
};

}  // namespace arranger::midi_io
