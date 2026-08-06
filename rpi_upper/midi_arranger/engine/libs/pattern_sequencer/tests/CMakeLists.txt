add_executable(pattern_sequencer_tests
    test_pattern_sequencer.cpp
)
target_link_libraries(pattern_sequencer_tests PRIVATE pattern_sequencer GTest::gtest_main)
include(GoogleTest)
gtest_discover_tests(pattern_sequencer_tests)
