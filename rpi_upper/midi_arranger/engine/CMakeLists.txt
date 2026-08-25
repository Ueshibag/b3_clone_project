cmake_minimum_required(VERSION 3.22)
project(midi_arranger LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(ARRANGER_BUILD_TESTS "Build unit tests" ON)
option(ARRANGER_BUILD_TOOLS "Build CLI debug/test tools" ON)
option(ARRANGER_BUILD_APP   "Build main engine executable" ON)

include(FetchContent)

if(ARRANGER_BUILD_TESTS)
    enable_testing()
endif()

# --- Dépendances tierces (portables desktop <-> RPi5 aarch64) ---
FetchContent_Declare(json
    URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
)
FetchContent_MakeAvailable(json)

if(ARRANGER_BUILD_TESTS)
    FetchContent_Declare(googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG        v1.15.2
    )
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)
endif()

# liblo (OSC) et bibliothèques MIDI/audio système (ALSA/PipeWire) sont
# recherchées via find_package/pkg-config : voir third_party/README.md

add_subdirectory(libs/chord_detector)
add_subdirectory(libs/style_library)
add_subdirectory(libs/voicing_engine)
add_subdirectory(libs/pattern_sequencer)
add_subdirectory(libs/humanize_engine)
add_subdirectory(libs/transport_fsm)
add_subdirectory(libs/midi_io)
add_subdirectory(libs/bb_bridge)
add_subdirectory(libs/metronome)
add_subdirectory(libs/osc_control)
add_subdirectory(libs/audio_bridge)

if(ARRANGER_BUILD_APP)
    add_subdirectory(app)
endif()

if(ARRANGER_BUILD_TOOLS)
    add_subdirectory(tools/style_validate)
    add_subdirectory(tools/style_player_cli)
    add_subdirectory(tools/chord_detector_replay)
    add_subdirectory(tools/bb_chord_bridge)
endif()
