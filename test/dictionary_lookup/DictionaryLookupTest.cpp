#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "lib/Txt/TxtToHtml.h"
#include "src/util/DictZip.h"
#include "src/util/Dictionary.h"
#include "src/util/DictionaryRegistry.h"

bool DictionaryRegistry::resolveBasePath(const char* folderName, std::string& basePathOut) {
  basePathOut = std::string("/dictionaries/") + folderName + "/" + folderName;
  return true;
}

bool DictZip::extractEntry(const char*, uint32_t, uint32_t, HalFile&, ExtractError*) { return false; }
size_t TxtToHtml::escapedHtmlSize(std::string_view text) { return text.size(); }
void TxtToHtml::appendEscapedHtml(std::string& out, std::string_view text) { out += text; }

namespace {

// StarDict's own order: g_ascii_strcasecmp, then strcmp. Bytes >= 0x80 compare raw.
bool stardictLess(const std::string& a, const std::string& b) {
  const auto fold = [](unsigned char c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; };
  for (size_t i = 0; i < a.size() && i < b.size(); i++) {
    if (fold(a[i]) != fold(b[i])) return fold(a[i]) < fold(b[i]);
  }
  if (a.size() != b.size()) return a.size() < b.size();
  return a < b;
}

void appendBe32(std::string& out, uint32_t v) {
  for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<char>(v >> shift));
}

// Writes /dictionaries/<name>/<name>.{ifo,idx,dict[,syn]}. Each definition is "def:<headword>". Filler
// entries give the .qidx several samples, so lookups go through a real bisect. Without them every
// search seeks the .idx (or .syn) exactly once.
void writeDictionary(const std::string& name, std::vector<std::string> headwords,
                     const std::vector<std::pair<std::string, std::string>>& synonyms = {}, int fillers = 300) {
  for (int i = 0; i < fillers; i++) {
    headwords.push_back("filler" + std::to_string(i));
    headwords.push_back("\xD0\xB6" + std::to_string(i));  // ж
  }
  std::sort(headwords.begin(), headwords.end(), stardictLess);

  std::string idx;
  std::string dict;
  for (const auto& headword : headwords) {
    const std::string definition = "def:" + headword;
    idx += headword;
    idx.push_back('\0');
    appendBe32(idx, dict.size());
    appendBe32(idx, definition.size());
    dict += definition;
  }

  std::vector<std::pair<std::string, uint32_t>> synEntries;
  for (const auto& [synonym, headword] : synonyms) {
    const auto it = std::find(headwords.begin(), headwords.end(), headword);
    synEntries.emplace_back(synonym, static_cast<uint32_t>(it - headwords.begin()));
  }
  std::sort(synEntries.begin(), synEntries.end(),
            [](const auto& a, const auto& b) { return stardictLess(a.first, b.first); });
  std::string syn;
  for (const auto& [synonym, ordinal] : synEntries) {
    syn += synonym;
    syn.push_back('\0');
    appendBe32(syn, ordinal);
  }

  const std::string base = "/dictionaries/" + name + "/" + name;
  Storage.put(base + ".ifo", "StarDict's dict ifo file\nversion=2.4.2\nsametypesequence=m\n");
  Storage.put(base + ".idx", idx);
  Storage.put(base + ".dict", dict);
  if (!syn.empty()) Storage.put(base + ".syn", syn);
}

struct Lookup {
  bool found = false;
  Dictionary::LookupResult result = Dictionary::LookupResult::NotFound;
  std::string headword;
  std::string definition;
};

Lookup lookup(const char* name, const char* word) {
  Dictionary dictionary;
  Lookup out;
  EXPECT_TRUE(dictionary.open(name));
  EXPECT_TRUE(dictionary.buildIndex());
  out.found = dictionary.lookup(word, out.definition, out.headword, &out.result);
  return out;
}

class DictionaryLookup : public ::testing::Test {
 protected:
  void SetUp() override { Storage.clear(); }
};

TEST_F(DictionaryLookup, CapitalizedWordFindsLowercaseHeadword) {
  writeDictionary("lower", {"книга", "école", "їжак"});

  for (const char* word : {"Книга", "КНИГА", "«Книга»,"}) {
    const Lookup hit = lookup("lower", word);
    EXPECT_TRUE(hit.found) << word;
    EXPECT_EQ(hit.result, Dictionary::LookupResult::Found) << word;
    EXPECT_EQ(hit.headword, "книга") << word;
    EXPECT_EQ(hit.definition, "def:книга") << word;
  }
  EXPECT_EQ(lookup("lower", "École").definition, "def:école");
  EXPECT_EQ(lookup("lower", "Їжак").definition, "def:їжак");
}

TEST_F(DictionaryLookup, CapitalCyrillicLettersOutsideRussian) {
  writeDictionary("cyr", {"ґанок", "єнот", "қала", "әке", "үй", "өзен", "ѣда", "ӏа", "ӂок", "ԑа"});

  EXPECT_EQ(lookup("cyr", "Ґанок").definition, "def:ґанок");  // Ukrainian, U+048A-04BF pairs
  EXPECT_EQ(lookup("cyr", "Єнот").definition, "def:єнот");    // U+0400-040F
  EXPECT_EQ(lookup("cyr", "Қала").definition, "def:қала");    // Kazakh
  EXPECT_EQ(lookup("cyr", "ӘКЕ").definition, "def:әке");      // Kazakh, U+04D0-052F pairs
  EXPECT_EQ(lookup("cyr", "Үй").definition, "def:үй");        // Kazakh
  EXPECT_EQ(lookup("cyr", "Өзен").definition, "def:өзен");    // Kazakh
  EXPECT_EQ(lookup("cyr", "Ѣда").definition, "def:ѣда");      // U+0460-0481 pairs
  EXPECT_EQ(lookup("cyr", "Ӏа").definition, "def:ӏа");        // U+04C0 -> U+04CF
  EXPECT_EQ(lookup("cyr", "Ӂок").definition, "def:ӂок");      // U+04C1-04CE, odd capitals
  EXPECT_EQ(lookup("cyr", "Ԑа").definition, "def:ԑа");        // Cyrillic Supplement
}

TEST_F(DictionaryLookup, YoInTheBookFindsYeHeadword) {
  writeDictionary("ye", {"елка", "еще"});

  EXPECT_EQ(lookup("ye", "ёлка").definition, "def:елка");
  EXPECT_EQ(lookup("ye", "Ёлка").definition, "def:елка");
  EXPECT_EQ(lookup("ye", "ещё").definition, "def:еще");
}

TEST_F(DictionaryLookup, YeInTheBookFindsYoHeadword) {
  writeDictionary("yo", {"ёлка", "ещё"});

  const Lookup hit = lookup("yo", "елка");
  EXPECT_TRUE(hit.found);
  EXPECT_EQ(hit.headword, "ёлка");
  EXPECT_EQ(hit.definition, "def:ёлка");
  EXPECT_EQ(lookup("yo", "Елка").definition, "def:ёлка");
  EXPECT_EQ(lookup("yo", "Еще").definition, "def:ещё");
}

TEST_F(DictionaryLookup, SeveralYoInOneWord) {
  writeDictionary("yo2", {"трёхзвёздочный", "четырёхзвёздочного"}, {{"трёхзвёздочными", "трёхзвёздочный"}});

  EXPECT_EQ(lookup("yo2", "Трехзвездочный").definition, "def:трёхзвёздочный");
  EXPECT_EQ(lookup("yo2", "четырехзвездочного").definition, "def:четырёхзвёздочного");
  EXPECT_NE(lookup("yo2", "трехзвездочными").definition.find("def:трёхзвёздочный"), std::string::npos);
}

TEST_F(DictionaryLookup, ExactFormComesFirst) {
  writeDictionary("exact", {"Москва", "Роза", "роза"});

  const Lookup city = lookup("exact", "Москва");
  EXPECT_TRUE(city.found);
  EXPECT_EQ(city.headword, "Москва");
  EXPECT_EQ(city.definition, "def:Москва");
  EXPECT_EQ(lookup("exact", "Роза").definition, "def:Роза");
  EXPECT_EQ(lookup("exact", "роза").definition, "def:роза");
  EXPECT_EQ(lookup("exact", "РОЗА").definition, "def:роза");
}

TEST_F(DictionaryLookup, SynonymMatchesLowercasedForm) {
  writeDictionary("syn", {"книга"}, {{"книгами", "книга"}});

  const Lookup hit = lookup("syn", "Книгами");
  EXPECT_TRUE(hit.found);
  EXPECT_NE(hit.definition.find("def:книга"), std::string::npos);
}

TEST_F(DictionaryLookup, SynonymMatchesYoAndYeForms) {
  writeDictionary("synyo", {"ёлка", "еж"}, {{"ёлками", "ёлка"}, {"ежами", "еж"}});

  EXPECT_NE(lookup("synyo", "елками").definition.find("def:ёлка"), std::string::npos);
  EXPECT_NE(lookup("synyo", "Елками").definition.find("def:ёлка"), std::string::npos);
  EXPECT_NE(lookup("synyo", "Ёжами").definition.find("def:еж"), std::string::npos);
}

TEST_F(DictionaryLookup, YeToYoProbesAreCapped) {
  writeDictionary("cap", {"книга"}, {{"книгами", "книга"}}, 0);
  const std::string idx = "/dictionaries/cap/cap.idx";
  const std::string syn = "/dictionaries/cap/cap.syn";

  // Six е: exact and lowercase forms only, in the .idx and again in the .syn.
  EXPECT_FALSE(lookup("cap", "Переселенческое").found);
  EXPECT_EQ(Storage.seeks(idx), 2);
  EXPECT_EQ(Storage.seeks(syn), 2);

  // Four е: every non-empty set of them is also tried as ё, 15 probes.
  EXPECT_FALSE(lookup("cap", "Перешеек").found);
  EXPECT_EQ(Storage.seeks(idx), 2 + 17);
  EXPECT_EQ(Storage.seeks(syn), 2 + 17);
}

TEST_F(DictionaryLookup, MissIsNotFound) {
  writeDictionary("miss", {"книга"});

  const Lookup miss = lookup("miss", "Кошка");
  EXPECT_FALSE(miss.found);
  EXPECT_EQ(miss.result, Dictionary::LookupResult::NotFound);
}

TEST_F(DictionaryLookup, EnglishLookupsAndStemmerUnchanged) {
  writeDictionary("en", {"dog", "walk", "story", "make", "Paris"}, {{"oxen", "dog"}});

  EXPECT_EQ(lookup("en", "Dog").definition, "def:dog");
  EXPECT_EQ(lookup("en", "dogs").definition, "def:dog");
  EXPECT_EQ(lookup("en", "WALKED").definition, "def:walk");
  EXPECT_EQ(lookup("en", "stories").definition, "def:story");
  EXPECT_EQ(lookup("en", "Making").definition, "def:make");
  EXPECT_EQ(lookup("en", "paris").headword, "Paris");
  EXPECT_NE(lookup("en", "Oxen").definition.find("def:dog"), std::string::npos);
  EXPECT_EQ(lookup("en", "cat").result, Dictionary::LookupResult::NotFound);
}

}  // namespace
