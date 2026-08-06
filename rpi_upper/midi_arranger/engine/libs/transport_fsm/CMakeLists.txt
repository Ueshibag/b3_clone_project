add_library(transport_fsm STATIC
    src/transport_fsm.cpp
)
target_include_directories(transport_fsm PUBLIC include)
target_link_libraries(transport_fsm PUBLIC style_library)

if(ARRANGER_BUILD_TESTS)
    add_subdirectory(tests)
endif()
