add_executable(bb_bridge_tests
    test_bb_bridge_chord.cpp
    test_bb_chord_bridge.cpp
)
target_link_libraries(bb_bridge_tests PRIVATE bb_bridge GTest::gtest_main)
include(GoogleTest)
gtest_discover_tests(bb_bridge_tests)
