add_library(humanize_engine STATIC
    src/humanize_engine.cpp
)
target_include_directories(humanize_engine PUBLIC include)
target_link_libraries(humanize_engine PUBLIC pattern_sequencer style_library)

if(ARRANGER_BUILD_TESTS)
    add_subdirectory(tests)
endif()
