add_executable(style_player_cli src/main.cpp)
target_link_libraries(style_player_cli PRIVATE
    style_library
    chord_detector
    voicing_engine
    pattern_sequencer
    humanize_engine
    transport_fsm
)
