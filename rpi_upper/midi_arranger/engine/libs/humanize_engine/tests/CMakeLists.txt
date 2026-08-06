add_executable(humanize_engine_tests
    test_humanize_engine.cpp
)
target_link_libraries(humanize_engine_tests PRIVATE humanize_engine GTest::gtest_main)
include(GoogleTest)
gtest_discover_tests(humanize_engine_tests)
