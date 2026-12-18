add_executable(GrayPassSkipTest GrayPassSkipTest.cpp)

target_include_directories(GrayPassSkipTest PRIVATE ../../src)

target_link_libraries(GrayPassSkipTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(GrayPassSkipTest)
