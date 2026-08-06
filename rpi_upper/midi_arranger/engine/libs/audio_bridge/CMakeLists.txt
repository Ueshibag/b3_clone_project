add_library(audio_bridge STATIC
    src/instrument_setup.cpp
    src/realtime_note_scheduler.cpp
)
target_include_directories(audio_bridge PUBLIC include)
target_link_libraries(audio_bridge PUBLIC midi_io style_library pattern_sequencer)

if(ARRANGER_BUILD_TESTS)
    add_subdirectory(tests)
endif()
