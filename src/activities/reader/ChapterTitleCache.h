#pragma once

#include <optional>
#include <string>

// The open chapter's contents title. The status bar is drawn twice per page and each lookup seeks
// book.bin twice, so the title is looked up once per spine item.
class ChapterTitleCache {
 public:
  // The title of `spine`, or nullptr when it has no contents entry. lookup(spine) returns
  // std::optional<std::string> and runs only when the spine item changes.
  template <typename Lookup>
  const std::string* get(const int spine, Lookup&& lookup) {
    if (spine_ != spine) {
      title_ = lookup(spine);
      spine_ = spine;
    }
    return title_ ? &*title_ : nullptr;
  }

 private:
  std::optional<int> spine_;
  std::optional<std::string> title_;
};
