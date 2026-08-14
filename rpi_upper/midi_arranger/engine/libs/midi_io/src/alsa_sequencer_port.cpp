#include "midi_io/alsa_sequencer_port.hpp"

#include <stdexcept>

#include "midi_io/alsa_event_parser.hpp"

namespace arranger::midi_io {

AlsaSequencerPort::AlsaSequencerPort(const std::string& client_name) {
    int err = snd_seq_open(&handle_, "default", SND_SEQ_OPEN_DUPLEX, 0);
    if (err < 0) {
        throw std::runtime_error("AlsaSequencerPort: échec de snd_seq_open: " +
                                  std::string(snd_strerror(err)));
    }

    snd_seq_set_client_name(handle_, client_name.c_str());

    input_port_ = snd_seq_create_simple_port(
        handle_, "arranger_in", SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE,
        SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
    if (input_port_ < 0) {
        snd_seq_close(handle_);
        throw std::runtime_error("AlsaSequencerPort: échec de création du port d'entrée: " +
                                  std::string(snd_strerror(input_port_)));
    }

    output_port_ = snd_seq_create_simple_port(
        handle_, "arranger_out", SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ,
        SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
    if (output_port_ < 0) {
        snd_seq_close(handle_);
        throw std::runtime_error("AlsaSequencerPort: échec de création du port de sortie: " +
                                  std::string(snd_strerror(output_port_)));
    }
}

AlsaSequencerPort::~AlsaSequencerPort() {
    if (handle_) snd_seq_close(handle_);
}

std::optional<MidiInputEvent> AlsaSequencerPort::poll_input() {
    if (snd_seq_event_input_pending(handle_, 1) <= 0) return std::nullopt;

    snd_seq_event_t* event = nullptr;
    int err = snd_seq_event_input(handle_, &event);
    if (err < 0 || event == nullptr) return std::nullopt;

    return parse_alsa_event(*event, std::chrono::steady_clock::now());
}

void AlsaSequencerPort::send_output(const MidiOutputEvent& event) {
    snd_seq_event_t ev;
    snd_seq_ev_clear(&ev);
    snd_seq_ev_set_source(&ev, output_port_);
    snd_seq_ev_set_subs(&ev);     // envoie à tous les abonnés (ex. FluidSynth via pw-link)
    snd_seq_ev_set_direct(&ev);  // immédiat, sans file d'attente/tempo ALSA

    if (event.is_note_on) {
        snd_seq_ev_set_noteon(&ev, event.channel, event.note, event.velocity);
    } else {
        snd_seq_ev_set_noteoff(&ev, event.channel, event.note, 0);
    }

    snd_seq_event_output_direct(handle_, &ev);
}

void AlsaSequencerPort::send_program_change(std::uint8_t channel, std::uint8_t program) {
    snd_seq_event_t ev;
    snd_seq_ev_clear(&ev);
    snd_seq_ev_set_source(&ev, output_port_);
    snd_seq_ev_set_subs(&ev);
    snd_seq_ev_set_direct(&ev);
    snd_seq_ev_set_pgmchange(&ev, channel, program);
    snd_seq_event_output_direct(handle_, &ev);
}

void AlsaSequencerPort::send_control_change(std::uint8_t channel, std::uint8_t controller,
                                             std::uint8_t value) {
    snd_seq_event_t ev;
    snd_seq_ev_clear(&ev);
    snd_seq_ev_set_source(&ev, output_port_);
    snd_seq_ev_set_subs(&ev);
    snd_seq_ev_set_direct(&ev);
    snd_seq_ev_set_controller(&ev, channel, controller, value);
    snd_seq_event_output_direct(handle_, &ev);
}

}  // namespace arranger::midi_io
