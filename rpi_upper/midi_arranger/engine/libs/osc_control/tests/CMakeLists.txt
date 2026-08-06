add_executable(osc_control_tests
    test_osc_command_parser.cpp
    test_osc_server.cpp
    test_osc_status_sender.cpp
)
target_link_libraries(osc_control_tests PRIVATE osc_control GTest::gtest_main)
include(GoogleTest)
gtest_discover_tests(osc_control_tests)
