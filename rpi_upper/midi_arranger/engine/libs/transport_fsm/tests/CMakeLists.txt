add_executable(transport_fsm_tests
    test_transport_fsm.cpp
)
target_link_libraries(transport_fsm_tests PRIVATE transport_fsm GTest::gtest_main)
include(GoogleTest)
gtest_discover_tests(transport_fsm_tests)
