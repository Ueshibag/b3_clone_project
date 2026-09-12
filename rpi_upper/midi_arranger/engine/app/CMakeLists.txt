add_executable(arranger_engine src/main.cpp)
target_link_libraries(arranger_engine PRIVATE
    chord_detector
    style_orchestrator
    section_navigation
    style_overrides
    midi_io
    metronome
    osc_control
)
