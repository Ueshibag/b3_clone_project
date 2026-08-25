# bb_bridge : reconciliation temps reel des deux claviers vers un flux
# d'accords unique, propre et non ambigu, destine au canal maitre de
# BackupBand (qui ne sait nativement reconcilier deux canaux MIDI separes --
# voir docs/decisions.md). Header-only : bb_bridge_chord.hpp (accord ->
# notes MIDI) et bb_chord_bridge.hpp (classe BBChordBridge, boucle
# temps reel testable via midi_io::FakeMidiPort).
add_library(bb_bridge INTERFACE)
target_include_directories(bb_bridge INTERFACE include)
target_link_libraries(bb_bridge INTERFACE chord_detector voicing_engine midi_io)

if(ARRANGER_BUILD_TESTS)
    add_subdirectory(tests)
endif()
