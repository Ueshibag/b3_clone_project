add_library(voicing_engine STATIC
    src/voicing_engine.cpp
)
target_include_directories(voicing_engine PUBLIC include)
target_link_libraries(voicing_engine PUBLIC chord_detector style_library)

if(ARRANGER_BUILD_TESTS)
    add_subdirectory(tests)
endif()
