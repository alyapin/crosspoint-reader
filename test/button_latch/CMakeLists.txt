add_executable(ButtonLatchTest ButtonLatchTest.cpp)

target_link_libraries(ButtonLatchTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(ButtonLatchTest)
