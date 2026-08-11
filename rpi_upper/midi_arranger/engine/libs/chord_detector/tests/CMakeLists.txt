add_executable(chord_detector_tests
    test_chord_analyzer.cpp
    test_note_hold_tracker.cpp
    test_dual_keyboard.cpp
)
target_link_libraries(chord_detector_tests PRIVATE chord_detector GTest::gtest_main)
include(GoogleTest)
gtest_discover_tests(chord_detector_tests)
