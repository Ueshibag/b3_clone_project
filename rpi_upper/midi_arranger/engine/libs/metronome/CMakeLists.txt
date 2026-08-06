add_library(metronome STATIC
    src/metronome.cpp
    src/bar_timing.cpp
)
target_include_directories(metronome PUBLIC include)
target_link_libraries(metronome PUBLIC midi_io)

if(ARRANGER_BUILD_TESTS)
    add_subdirectory(tests)
endif()
