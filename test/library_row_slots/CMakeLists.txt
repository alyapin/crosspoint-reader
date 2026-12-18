add_executable(LibraryRowSlotsTest
  LibraryRowSlotsTest.cpp
)

target_include_directories(LibraryRowSlotsTest PRIVATE
  ${REPO_ROOT}/src/activities/library
)

target_link_libraries(LibraryRowSlotsTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(LibraryRowSlotsTest)
