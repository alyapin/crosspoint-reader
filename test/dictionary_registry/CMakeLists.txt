add_executable(DictionaryRegistryTest
  DictionaryRegistryTest.cpp
  ${REPO_ROOT}/src/util/DictionaryRegistry.cpp
  ${REPO_ROOT}/lib/Epub/Epub/hyphenation/Hyphenator.cpp
  ${REPO_ROOT}/lib/Epub/Epub/hyphenation/LanguageRegistry.cpp
  ${REPO_ROOT}/lib/Epub/Epub/hyphenation/LiangHyphenation.cpp
  ${REPO_ROOT}/lib/Epub/Epub/hyphenation/HyphenationCommon.cpp
  ${REPO_ROOT}/lib/Utf8/Utf8.cpp
)
# The library builder's in-memory HalStorage enumerates directories, which is
# all the dictionary scan needs.
target_include_directories(DictionaryRegistryTest PRIVATE
  ${REPO_ROOT}/src/util
  ${REPO_ROOT}/lib/Epub
  ${REPO_ROOT}/lib/Utf8
  ${REPO_ROOT}/test/library_builder/stubs
)
target_link_libraries(DictionaryRegistryTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(DictionaryRegistryTest)
