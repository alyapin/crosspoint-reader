#include <Epub/hyphenation/Hyphenator.h>
#include <HalStorage.h>
#include <gtest/gtest.h>

#include <string>

#include "DictionaryRegistry.h"

namespace {

void addDictionary(const std::string& root, const std::string& folder) {
  fake::add(root + "/" + folder + "/d.idx");
  fake::add(root + "/" + folder + "/d.dict.dz");
}

class DictionaryRegistryTest : public ::testing::Test {
 protected:
  void SetUp() override { fake::reset(); }
  void TearDown() override { fake::reset(); }
};

TEST(PrimaryLanguageTest, NormalizesBookLanguageTags) {
  EXPECT_EQ(Hyphenator::primaryLanguage("ru"), "ru");
  EXPECT_EQ(Hyphenator::primaryLanguage("ru-RU"), "ru");
  EXPECT_EQ(Hyphenator::primaryLanguage("rus"), "ru");
  EXPECT_EQ(Hyphenator::primaryLanguage("RUS"), "ru");
  EXPECT_EQ(Hyphenator::primaryLanguage("en-US"), "en");
  EXPECT_EQ(Hyphenator::primaryLanguage("eng"), "en");
  EXPECT_EQ(Hyphenator::primaryLanguage("es-419"), "es");
  EXPECT_EQ(Hyphenator::primaryLanguage("spa"), "es");
  EXPECT_EQ(Hyphenator::primaryLanguage("pt_BR"), "pt");
  EXPECT_EQ(Hyphenator::primaryLanguage(""), "");
}

TEST(MatchesLanguageTest, CodeMustEndAtSeparatorOrNameEnd) {
  using DictionaryRegistry::matchesLanguage;
  EXPECT_TRUE(matchesLanguage("ru-ozhegov", "ru"));
  EXPECT_TRUE(matchesLanguage("en-ru mueller", "en"));
  EXPECT_TRUE(matchesLanguage("es_en", "es"));
  EXPECT_TRUE(matchesLanguage("es mini", "es"));
  EXPECT_TRUE(matchesLanguage("es", "es"));
  EXPECT_FALSE(matchesLanguage("estonian", "es"));
  EXPECT_FALSE(matchesLanguage("e", "es"));
  EXPECT_FALSE(matchesLanguage("ru-ozhegov", "en"));
  EXPECT_FALSE(matchesLanguage("ru-ozhegov", ""));
}

TEST(MatchesLanguageTest, IgnoresCase) {
  using DictionaryRegistry::matchesLanguage;
  EXPECT_TRUE(matchesLanguage("RU-Ozhegov", "ru"));
  EXPECT_TRUE(matchesLanguage("En_Webster", "en"));
}

TEST_F(DictionaryRegistryTest, NoneResolvesToNothing) {
  addDictionary("/dictionaries", "ru-ozhegov");
  EXPECT_EQ(DictionaryRegistry::folderForBook("", "ru"), "");
}

TEST_F(DictionaryRegistryTest, FixedChoiceIgnoresBookLanguage) {
  addDictionary("/dictionaries", "ru-ozhegov");
  addDictionary("/dictionaries", "webster");
  EXPECT_EQ(DictionaryRegistry::folderForBook("webster", "ru"), "webster");
  EXPECT_EQ(DictionaryRegistry::folderForBook("webster", ""), "webster");
}

TEST_F(DictionaryRegistryTest, AutoPicksFolderByBookLanguage) {
  addDictionary("/dictionaries", "en-webster");
  addDictionary("/dictionaries", "estonian");
  addDictionary("/.dictionaries", "ru-ozhegov");
  addDictionary("/dictionaries", "es_en");
  EXPECT_EQ(DictionaryRegistry::folderForBook(DictionaryRegistry::AUTO, "ru-RU"), "ru-ozhegov");
  EXPECT_EQ(DictionaryRegistry::folderForBook(DictionaryRegistry::AUTO, "eng"), "en-webster");
  EXPECT_EQ(DictionaryRegistry::folderForBook(DictionaryRegistry::AUTO, "es-419"), "es_en");
}

TEST_F(DictionaryRegistryTest, AutoTakesFirstMatchInSortedOrder) {
  addDictionary("/dictionaries", "en-webster");
  addDictionary("/dictionaries", "EN-Collins");
  addDictionary("/dictionaries", "en_ru mueller");
  EXPECT_EQ(DictionaryRegistry::folderForBook(DictionaryRegistry::AUTO, "en"), "EN-Collins");
}

TEST_F(DictionaryRegistryTest, AutoWithoutMatchOrLanguageResolvesToNothing) {
  addDictionary("/dictionaries", "ru-ozhegov");
  addDictionary("/dictionaries", "estonian");
  EXPECT_EQ(DictionaryRegistry::folderForBook(DictionaryRegistry::AUTO, "es"), "");
  EXPECT_EQ(DictionaryRegistry::folderForBook(DictionaryRegistry::AUTO, ""), "");
  EXPECT_EQ(DictionaryRegistry::folderForBook(DictionaryRegistry::AUTO, "und"), "");
}

TEST_F(DictionaryRegistryTest, AutoSkipsUnusableFolders) {
  fake::add("/dictionaries/ru-broken/d.idx");
  addDictionary("/dictionaries", "ru-ozhegov");
  EXPECT_EQ(DictionaryRegistry::folderForBook(DictionaryRegistry::AUTO, "ru"), "ru-ozhegov");
}

}  // namespace
