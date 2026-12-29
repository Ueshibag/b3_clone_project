#include "osc_control/osc_status_sender.hpp"

#include <stdexcept>

namespace arranger::osc_control {

OscStatusSender::OscStatusSender(const std::string& host, int port) {
    const std::string port_str = std::to_string(port);
    address_ = lo_address_new(host.c_str(), port_str.c_str());
    if (!address_) {
        throw std::runtime_error("OscStatusSender: échec de résolution de l'adresse " + host + ":" +
                                  port_str);
    }
}

OscStatusSender::~OscStatusSender() {
    if (address_) lo_address_free(address_);
}

void OscStatusSender::send_transport_state(const std::string& state_name) {
    lo_send(address_, "/arrangeur/status/transport_state", "s", state_name.c_str());
}

void OscStatusSender::send_current_chord(const std::string& chord_symbol) {
    lo_send(address_, "/arrangeur/status/chord", "s", chord_symbol.c_str());
}

void OscStatusSender::send_tempo(double bpm) {
    lo_send(address_, "/arrangeur/status/tempo", "f", static_cast<float>(bpm));
}

void OscStatusSender::send_style_tempo(double bpm) {
    lo_send(address_, "/arrangeur/status/style_tempo", "f", static_cast<float>(bpm));
}

void OscStatusSender::send_instrument_enabled(const std::string& instrument_name, bool enabled) {
    lo_send(address_, "/arrangeur/status/instrument", "si", instrument_name.c_str(),
            enabled ? 1 : 0);
}

void OscStatusSender::send_current_beat(int beat_index) {
    lo_send(address_, "/arrangeur/status/beat", "i", beat_index);
}

}  // namespace arranger::osc_control
