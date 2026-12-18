add_executable(IdleIndexBuildTest IdleIndexBuildTest.cpp)

target_include_directories(IdleIndexBuildTest PRIVATE ../../src)

target_link_libraries(IdleIndexBuildTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(IdleIndexBuildTest)
