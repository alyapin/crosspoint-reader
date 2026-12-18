add_executable(DeferredProgressTest DeferredProgressTest.cpp)

target_include_directories(DeferredProgressTest PRIVATE ../../src)

target_link_libraries(DeferredProgressTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(DeferredProgressTest)
