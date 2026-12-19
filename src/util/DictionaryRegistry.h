#pragma once

#include <string>
#include <vector>

// One StarDict dictionary found under /dictionaries or /.dictionaries: a
// subfolder holding <stem>.idx plus <stem>.dict or <stem>.dict.dz.
struct DictionaryEntry {
  std::string name;  // subfolder name (shown to the user, stored in settings)
  std::string stem;  // index basename without .idx
};

namespace DictionaryRegistry {

// SETTINGS.dictionaryName value for picking the dictionary by book language.
// '*' cannot appear in a FAT folder name.
inline constexpr char AUTO[] = "*";

// Scan /dictionaries/*/ and /.dictionaries/*/ for dictionaries. Folders with
// multiple index stems are ambiguous and skipped. Result is sorted
// case-insensitively by name.
void discover(std::vector<DictionaryEntry>& out);

// Resolve a folder name to its extensionless base path
// ("/dictionaries/<folder>/<stem>" or "/.dictionaries/<folder>/<stem>").
// Returns false if the folder holds no usable dictionary in either root.
bool resolveBasePath(const char* folderName, std::string& basePathOut);

// True when folderName starts with the language code, ignoring case, followed
// by '-', '_', ' ' or the end of the name: "en-ru" matches "en", "estonian"
// does not match "es".
bool matchesLanguage(const std::string& folderName, const std::string& language);

// Folder to open for a book: empty for None, the stored name for a fixed
// choice, and in Auto mode the first folder matching the book's primary
// language, or empty when none does.
std::string folderForBook(const char* setting, const std::string& bookLanguage);

}  // namespace DictionaryRegistry
