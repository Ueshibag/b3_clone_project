add_library(chord_detector STATIC
    src/chord.cpp
    src/chord_template.cpp
    src/chord_analyzer.cpp
    src/note_hold_tracker.cpp
    src/dual_keyboard.cpp
)
target_include_directories(chord_detector PUBLIC include)
target_link_libraries(chord_detector PUBLIC nlohmann_json::nlohmann_json)

if(ARRANGER_BUILD_TESTS)
    add_subdirectory(tests)
endif()
