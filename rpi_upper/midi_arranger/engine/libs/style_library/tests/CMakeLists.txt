add_executable(style_library_tests
    test_midi_file.cpp
    test_style_loader.cpp
)
target_link_libraries(style_library_tests PRIVATE style_library GTest::gtest_main)
include(GoogleTest)
gtest_discover_tests(style_library_tests)
