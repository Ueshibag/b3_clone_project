add_executable(arranger_engine src/main.cpp)
target_link_libraries(arranger_engine PRIVATE
    chord_detector
    style_library
    voicing_engine
    humanize_engine
    pattern_sequencer
    transport_fsm
    midi_io
    metronome
    osc_control
    audio_bridge
)
