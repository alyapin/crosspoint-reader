add_executable(ChapterPrebuildTest ChapterPrebuildTest.cpp)

target_include_directories(ChapterPrebuildTest PRIVATE ../../src ${REPO_ROOT}/test/zip_file/stubs)

target_link_libraries(ChapterPrebuildTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(ChapterPrebuildTest)
