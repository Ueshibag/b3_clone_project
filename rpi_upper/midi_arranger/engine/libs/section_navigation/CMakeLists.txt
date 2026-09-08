add_library(section_navigation STATIC
    src/section_navigation.cpp
)
target_include_directories(section_navigation PUBLIC include)
target_link_libraries(section_navigation PUBLIC cadenza_core)

if(ARRANGER_BUILD_TESTS)
    add_subdirectory(tests)
endif()
