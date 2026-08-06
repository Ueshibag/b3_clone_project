find_package(ALSA REQUIRED)

add_library(midi_io STATIC
    src/alsa_event_parser.cpp
    src/alsa_sequencer_port.cpp
    src/input_dispatch.cpp
    src/event_conversion.cpp
)
target_include_directories(midi_io PUBLIC include)
target_link_libraries(midi_io PUBLIC chord_detector pattern_sequencer ALSA::ALSA)

if(ARRANGER_BUILD_TESTS)
    add_subdirectory(tests)
endif()
