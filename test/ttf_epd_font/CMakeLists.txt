set(FREEINK_FONT ${REPO_ROOT}/freeink-sdk/libs/font/FreeInkFont)
file(GLOB FREETYPE_UNITS ${FREEINK_FONT}/src/freetype/*.c)

add_library(ttf_epd_font_freetype STATIC ${FREETYPE_UNITS} ${FREEINK_FONT}/src/FontAlloc.c)
target_include_directories(ttf_epd_font_freetype PUBLIC
  ${FREEINK_FONT}/include
  ${FREEINK_FONT}/third_party/freetype/include
)
target_compile_definitions(ttf_epd_font_freetype PUBLIC FREEINK_FONT_ENABLE_AUTOHINT=1)

add_executable(TtfEpdFontTest
  TtfEpdFontTest.cpp
  ${REPO_ROOT}/lib/EpdFont/TtfEpdFont.cpp
  ${REPO_ROOT}/lib/EpdFont/EpdFont.cpp
  ${REPO_ROOT}/lib/EpdFont/EpdFontFamily.cpp
  ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  ${FREEINK_FONT}/src/FtFont.cpp
  ${FREEINK_FONT}/src/Gsub.cpp
  ${FREEINK_FONT}/src/Gpos.cpp
)
target_include_directories(TtfEpdFontTest PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/stubs
  ${REPO_ROOT}/lib/EpdFont
  ${REPO_ROOT}/lib/Utf8
)
target_compile_definitions(TtfEpdFontTest PRIVATE
  BOARD_HAS_PSRAM
  FONT_FIXTURE="${REPO_ROOT}/freeink-sdk/libs/book/FreeInkBook/test/fixtures/fonts/DejaVuSans.ttf"
)
target_link_libraries(TtfEpdFontTest PRIVATE ttf_epd_font_freetype crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(TtfEpdFontTest)
