add_executable(ChapterTitleCacheTest ChapterTitleCacheTest.cpp)

target_include_directories(ChapterTitleCacheTest PRIVATE ../../src)

target_link_libraries(ChapterTitleCacheTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(ChapterTitleCacheTest)
