#pragma once
#include <alsa/asoundlib.h>

#include <string>

#include "midi_io/midi_port.hpp"

namespace arranger::midi_io {

// Implémentation réelle de MidiPort via le séquenceur ALSA (snd_seq).
// Ouvre un client avec un port d'entrée (les autres applications, ex.
// l'Arduino Due via pw-link, peuvent y écrire) et un port de sortie (les
// autres applications, ex. FluidSynth, peuvent s'y abonner) -- voir le
// diagramme d'architecture dans docs/architecture/.
//
// IMPORTANT -- testabilité : cette classe touche directement au sous-système
// ALSA du système d'exploitation (nécessite /dev/snd/seq). Elle n'est donc
// PAS couverte par les tests unitaires de ce module (aucun environnement de
// CI/sandbox ne dispose d'un séquenceur ALSA réel). Le code appelant doit
// être écrit contre l'interface MidiPort et testé avec FakeMidiPort ; cette
// classe elle-même se valide manuellement sur le RPi5 cible, par exemple :
//   - `aconnect -l` pour vérifier que le client apparaît avec ses deux ports
//   - `aconnect <port Arduino Due> <port d'entrée arranger_in>` pour router
//   - `aseqdump -p arranger_in` pour observer les événements reçus
//   - un synthé de test (`fluidsynth -a alsa -m alsa_seq ...`) abonné au
//     port de sortie pour vérifier l'émission
class AlsaSequencerPort : public MidiPort {
public:
    explicit AlsaSequencerPort(const std::string& client_name);
    ~AlsaSequencerPort() override;

    AlsaSequencerPort(const AlsaSequencerPort&) = delete;
    AlsaSequencerPort& operator=(const AlsaSequencerPort&) = delete;

    [[nodiscard]] std::optional<MidiInputEvent> poll_input() override;
    void send_output(const MidiOutputEvent& event) override;
    void send_program_change(std::uint8_t channel, std::uint8_t program) override;
    void send_control_change(std::uint8_t channel, std::uint8_t controller, std::uint8_t value) override;

    [[nodiscard]] int input_port_id() const { return input_port_; }
    [[nodiscard]] int output_port_id() const { return output_port_; }

private:
    snd_seq_t* handle_ = nullptr;
    int input_port_ = -1;
    int output_port_ = -1;
};

}  // namespace arranger::midi_io
