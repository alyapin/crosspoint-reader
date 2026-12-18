add_executable(PerfTraceTest PerfTraceTest.cpp)

target_include_directories(PerfTraceTest PRIVATE ../../src)

target_link_libraries(PerfTraceTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(PerfTraceTest)
