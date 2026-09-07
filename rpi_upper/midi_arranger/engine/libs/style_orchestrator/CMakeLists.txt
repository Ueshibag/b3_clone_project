add_library(style_orchestrator STATIC
    src/style_orchestrator.cpp
)
target_include_directories(style_orchestrator PUBLIC include)
target_link_libraries(style_orchestrator PUBLIC cadenza_core midi_io chord_detector)

if(ARRANGER_BUILD_TESTS)
    add_subdirectory(tests)
endif()
