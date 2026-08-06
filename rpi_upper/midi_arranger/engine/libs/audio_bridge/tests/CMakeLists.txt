add_executable(audio_bridge_tests
    test_instrument_setup.cpp
    test_realtime_note_scheduler.cpp
)
target_link_libraries(audio_bridge_tests PRIVATE audio_bridge GTest::gtest_main)
include(GoogleTest)
gtest_discover_tests(audio_bridge_tests)
