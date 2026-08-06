add_library(style_library STATIC
    src/midi_file.cpp
    src/style.cpp
    src/style_loader.cpp
)
target_include_directories(style_library PUBLIC include)
target_link_libraries(style_library PUBLIC nlohmann_json::nlohmann_json)

if(ARRANGER_BUILD_TESTS)
    add_subdirectory(tests)
endif()
