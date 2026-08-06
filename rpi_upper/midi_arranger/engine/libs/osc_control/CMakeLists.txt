find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBLO REQUIRED IMPORTED_TARGET liblo)

add_library(osc_control STATIC
    src/osc_command.cpp
    src/osc_server.cpp
    src/osc_status_sender.cpp
)
target_include_directories(osc_control PUBLIC include)
target_link_libraries(osc_control PUBLIC PkgConfig::LIBLO)

if(ARRANGER_BUILD_TESTS)
    add_subdirectory(tests)
endif()
