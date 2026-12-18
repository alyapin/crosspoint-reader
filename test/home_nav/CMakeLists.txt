add_executable(HomeNavTest RefreshBudgetTest.cpp RecentBookCacheTest.cpp)

target_include_directories(HomeNavTest PRIVATE ../../src)

target_link_libraries(HomeNavTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(HomeNavTest)
