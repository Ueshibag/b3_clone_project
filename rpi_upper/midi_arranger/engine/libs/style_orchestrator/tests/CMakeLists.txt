add_executable(style_orchestrator_tests
    test_style_orchestrator.cpp
    test_chord_bridge.cpp
)
target_link_libraries(style_orchestrator_tests PRIVATE style_orchestrator GTest::gtest_main)
include(GoogleTest)
gtest_discover_tests(style_orchestrator_tests)
