add_executable(metronome_tests
    test_metronome.cpp
    test_bar_timing.cpp
)
target_link_libraries(metronome_tests PRIVATE metronome GTest::gtest_main)
include(GoogleTest)
gtest_discover_tests(metronome_tests)
