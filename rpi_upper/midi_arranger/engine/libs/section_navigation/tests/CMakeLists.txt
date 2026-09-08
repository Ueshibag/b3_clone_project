add_executable(section_navigation_tests
    test_section_navigation.cpp
)
target_link_libraries(section_navigation_tests PRIVATE section_navigation GTest::gtest_main)
include(GoogleTest)
gtest_discover_tests(section_navigation_tests)
