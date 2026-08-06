add_library(pattern_sequencer STATIC
    src/pattern_sequencer.cpp
)
target_include_directories(pattern_sequencer PUBLIC include)
target_link_libraries(pattern_sequencer PUBLIC chord_detector style_library voicing_engine)

if(ARRANGER_BUILD_TESTS)
    add_subdirectory(tests)
endif()
