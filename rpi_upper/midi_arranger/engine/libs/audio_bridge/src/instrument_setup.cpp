#include "audio_bridge/instrument_setup.hpp"

namespace arranger::audio_bridge {

void configure_instruments(const style_library::Style& style, midi_io::MidiPort& port) {
    for (const auto& [name, config] : style.instruments) {
        (void)name;
        if (config.program.has_value()) {
            port.send_program_change(config.channel, *config.program);
        }
    }
}

}  // namespace arranger::audio_bridge
