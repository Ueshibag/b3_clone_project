add_executable(style_overrides_tests
    test_style_overrides.cpp
)
target_link_libraries(style_overrides_tests PRIVATE style_overrides GTest::gtest_main)
include(GoogleTest)
gtest_discover_tests(style_overrides_tests)
