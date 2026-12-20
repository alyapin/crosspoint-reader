add_executable(ExperimentsTest ExperimentsTest.cpp)

target_include_directories(ExperimentsTest PRIVATE ../../src ../../lib/Serialization)

target_link_libraries(ExperimentsTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(ExperimentsTest)
