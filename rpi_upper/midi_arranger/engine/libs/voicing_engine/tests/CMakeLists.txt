add_executable(voicing_engine_tests
    test_voicing_engine.cpp
)
target_link_libraries(voicing_engine_tests PRIVATE voicing_engine GTest::gtest_main)
include(GoogleTest)
gtest_discover_tests(voicing_engine_tests)
