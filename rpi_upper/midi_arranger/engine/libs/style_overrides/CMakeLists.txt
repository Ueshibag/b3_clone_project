add_library(style_overrides STATIC
    src/style_overrides.cpp
)
target_include_directories(style_overrides PUBLIC include)
target_link_libraries(style_overrides PUBLIC cadenza_core nlohmann_json::nlohmann_json)

if(ARRANGER_BUILD_TESTS)
    add_subdirectory(tests)
endif()
