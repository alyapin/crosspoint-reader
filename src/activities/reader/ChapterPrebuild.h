#pragma once

// Near the end of a chapter the book pager lays out the next one first, after a short idle, so the turn into
// it reads a finished layout instead of waiting for the chapter's HTML, CSS and first pages.
namespace chapter_prebuild {

// The last pages of a chapter, where its successor is built first.
constexpr int END_PAGES = 3;

// The reader is on one of the last END_PAGES of a laid-out chapter of pageCount pages, and the next chapter
// has no finished layout yet.
constexpr bool buildNextFirst(const int page, const int pageCount, const bool nextLaidOut) {
  return !nextLaidOut && pageCount > 0 && page >= pageCount - END_PAGES;
}

}  // namespace chapter_prebuild
