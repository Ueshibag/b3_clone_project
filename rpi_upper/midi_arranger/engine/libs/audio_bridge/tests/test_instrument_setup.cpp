#include <gtest/gtest.h>

#include "audio_bridge/instrument_setup.hpp"

using namespace arranger::audio_bridge;
using namespace arranger::style_library;
using arranger::midi_io::FakeMidiPort;

TEST(ConfigureInstruments, EnvoieUnProgramChangePourChaqueInstrumentAvecProgramme) {
    Style style;
    style.instruments["bass"] = InstrumentConfig{1, std::uint8_t{33}, std::nullopt};
    style.instruments["piano"] = InstrumentConfig{4, std::uint8_t{0}, std::nullopt};

    FakeMidiPort port;
    configure_instruments(style, port);

    ASSERT_EQ(port.sent_program_changes().size(), 2u);

    bool found_bass = false, found_piano = false;
    for (const auto& pc : port.sent_program_changes()) {
        if (pc.channel == 1 && pc.program == 33) found_bass = true;
        if (pc.channel == 4 && pc.program == 0) found_piano = true;
    }
    EXPECT_TRUE(found_bass);
    EXPECT_TRUE(found_piano);
}

TEST(ConfigureInstruments, InstrumentSansProgrammeNEnvoieRien) {
    Style style;
    style.instruments["drums"] = InstrumentConfig{9, std::nullopt, std::string("jazz_kit")};

    FakeMidiPort port;
    configure_instruments(style, port);

    EXPECT_TRUE(port.sent_program_changes().empty());
}
