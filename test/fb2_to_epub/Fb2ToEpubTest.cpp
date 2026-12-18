// Adapted from guloff/folio-firmware (MIT)

#include <MinizConfig.h>
#include <expat.h>
#include <gtest/gtest.h>

#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "Fb2ToEpub.h"
#include "StoredZipWriter.h"

namespace {

// Feeds the document in small chunks so tags, UTF-8 and base64 straddle them.
class StringInput : public Fb2ToEpub::Input {
 public:
  explicit StringInput(std::string doc, size_t chunk = 7) : doc(std::move(doc)), chunk(chunk) {}
  bool stream(Fb2ToEpub::Sink sink, void* ctx) override {
    streams++;
    for (size_t i = 0; i < doc.size(); i += chunk) {
      if (!sink(ctx, doc.data() + i, std::min(chunk, doc.size() - i))) return true;
      consumed = i + chunk;
    }
    return true;
  }
  std::string doc;
  size_t chunk;
  int streams = 0;
  size_t consumed = 0;
};

class MapOutput : public Fb2ToEpub::Output {
 public:
  bool beginFile(const char* name) override {
    if (open) return false;
    open = true;
    order.emplace_back(name);
    files[name].clear();
    return true;
  }
  bool write(const char* data, size_t len) override {
    if (!open) return false;
    files[order.back()].append(data, len);
    return true;
  }
  bool endFile() override {
    const bool was = open;
    open = false;
    return was;
  }
  std::vector<std::string> order;
  std::map<std::string, std::string> files;
  bool open = false;
};

bool wellFormed(const std::string& xml) {
  XML_Parser p = XML_ParserCreate(nullptr);
  const bool ok = XML_Parse(p, xml.data(), static_cast<int>(xml.size()), XML_TRUE) == XML_STATUS_OK;
  XML_ParserFree(p);
  return ok;
}

bool contains(const std::string& haystack, const std::string& needle) {
  return haystack.find(needle) != std::string::npos;
}

std::string repeat(const std::string& s, int n) {
  std::string out;
  for (int i = 0; i < n; i++) out += s;
  return out;
}

const std::string COVER_BYTES = std::string("\xFF\xD8\xFF\xE0", 4) + "folio-cover";
const std::string COVER_BASE64 = "/9j/4GZvbGlv\nLWNvdmVy";  // COVER_BYTES, wrapped like real FB2

std::string sampleBook(const std::string& chapterOneText) {
  return std::string(
             "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
             "<FictionBook xmlns=\"http://www.gribuser.ru/xml/fictionbook/2.0\" "
             "xmlns:l=\"http://www.w3.org/1999/xlink\">"
             "<description><title-info><genre>prose</genre>"
             "<author><first-name>Лев</first-name><middle-name>Николаевич</middle-name>"
             "<last-name>Толстой</last-name></author>"
             "<author><nickname>Соавтор</nickname></author>"
             "<book-title>Тестовая  книга</book-title>"
             "<annotation><p>Аннотация</p></annotation>"
             "<coverpage><image l:href=\"#cover.jpg\"/></coverpage><lang>ru</lang></title-info>"
             "<document-info><author><nickname>верстальщик</nickname></author></document-info>"
             "</description>"
             "<body><title><p>Лев Толстой</p><p>Тестовая книга</p></title>"
             "<epigraph><p>Эпиграф &amp; цитата</p><text-author>Кто-то</text-author></epigraph>"
             "<section><title><p>Часть первая</p></title>"
             "<section><title><p>Глава 1</p></title>"
             "<p>Начало <emphasis>курсив</emphasis> и <strong>жирный</strong> текст"
             "<a l:href=\"#n1\" type=\"note\">[1]</a>.</p><p>") +
         chapterOneText +
         "</p></section>"
         "<section><title><p>Глава 2</p></title>"
         "<poem><title><p>Стих</p></title><stanza><v>Строка один</v><v>Строка два</v></stanza></poem>"
         "<empty-line/><p>Ссылка <a l:href=\"http://example.com/?a=1&amp;b=2\">наружу</a></p>"
         "</section></section></body>"
         "<body name=\"notes\"><title><p>Примечания</p></title>"
         "<section id=\"n1\"><title><p>1</p></title><p>Текст сноски</p></section></body>"
         "<binary id=\"cover.jpg\" content-type=\"image/jpeg\">" +
         COVER_BASE64 +
         "</binary>"
         "<binary id=\"unused.bmp\" content-type=\"image/bmp\">AAAA</binary>"
         "</FictionBook>";
}

const std::string LONG_TEXT = repeat("Длинный текст главы. ", 120);

TEST(Fb2ToEpub, ReadsMetadataFromTitleInfoOnly) {
  StringInput input(sampleBook("x"));
  Fb2ToEpub::Metadata meta;
  ASSERT_TRUE(Fb2ToEpub::readMetadata(input, meta));
  EXPECT_EQ(meta.title, "Тестовая книга");
  ASSERT_EQ(meta.authors.size(), 2u);
  EXPECT_EQ(meta.authors[0], "Лев Николаевич Толстой");
  EXPECT_EQ(meta.authors[1], "Соавтор");
  EXPECT_EQ(meta.language, "ru");
  EXPECT_EQ(meta.coverId, "cover.jpg");
  // Stops after </description>, well before the body.
  EXPECT_LT(input.consumed, input.doc.find("<body>") + 16);
}

TEST(Fb2ToEpub, MetadataNeedsOnlyTheDescription) {
  StringInput input(
      "<FictionBook><description><title-info><book-title>Т</book-title></title-info></description><body><p>");
  Fb2ToEpub::Metadata meta;
  ASSERT_TRUE(Fb2ToEpub::readMetadata(input, meta));
  EXPECT_EQ(meta.title, "Т");
}

TEST(Fb2ToEpub, RejectsOtherXml) {
  StringInput input("<html><body><p>hi</p></body></html>");
  MapOutput out;
  Fb2ToEpub converter;
  EXPECT_FALSE(converter.convert(input, out));
  Fb2ToEpub::Metadata meta;
  EXPECT_FALSE(Fb2ToEpub::readMetadata(input, meta));
}

TEST(Fb2ToEpub, WritesPackageInOrder) {
  StringInput input(sampleBook(LONG_TEXT));
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  EXPECT_EQ(input.streams, 2);

  const std::vector<std::string> expected = {"mimetype",          "META-INF/container.xml", "OEBPS/style.css",
                                             "OEBPS/cover.xhtml", "OEBPS/s1.xhtml",         "OEBPS/s2.xhtml",
                                             "OEBPS/s3.xhtml",    "OEBPS/s4.xhtml",         "OEBPS/img0.jpg",
                                             "OEBPS/content.opf", "OEBPS/toc.ncx"};
  EXPECT_EQ(out.order, expected);
  EXPECT_EQ(out.files["mimetype"], "application/epub+zip");
  for (const auto& [name, data] : out.files) {
    if (name.ends_with(".xhtml") || name.ends_with(".opf") || name.ends_with(".ncx") || name.ends_with(".xml")) {
      EXPECT_TRUE(wellFormed(data)) << name << "\n" << data;
    }
  }
}

TEST(Fb2ToEpub, MapsContentMarkup) {
  StringInput input(sampleBook(LONG_TEXT));
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  const std::string& s1 = out.files["OEBPS/s1.xhtml"];
  EXPECT_TRUE(contains(s1, "<h1 class=\"title\">Лев Толстой<br/>Тестовая книга</h1>"));
  EXPECT_TRUE(contains(
      s1, "<div class=\"epigraph\"><p class=\"epigraph\">Эпиграф &amp; цитата</p><p class=\"text-author\">Кто-то</p>"));
  // The epigraph's inset holds for its author line too.
  EXPECT_TRUE(contains(out.files["OEBPS/style.css"], "div.epigraph{margin-left:30%}"));
  EXPECT_FALSE(contains(s1, "Аннотация"));

  // The top-level section opens a file of its own after the body title.
  const std::string& s2 = out.files["OEBPS/s2.xhtml"];
  EXPECT_TRUE(contains(s2, "<body><div class=\"section\" id=\"fb2s1\"><h2 class=\"title\">Часть первая</h2>"));
  EXPECT_TRUE(contains(s2, "<h3 class=\"title\">Глава 1</h3>"));
  EXPECT_TRUE(contains(s2, "<em>курсив</em> и <strong>жирный</strong>"));

  // Глава 2 opens a file of its own, re-opening the enclosing section.
  const std::string& s3 = out.files["OEBPS/s3.xhtml"];
  EXPECT_TRUE(contains(s3, "<body><div class=\"section\"><div class=\"section\" id=\"fb2s3\"><h3"));
  EXPECT_TRUE(contains(s3,
                       "<div class=\"poem\"><h4 class=\"title\">Стих</h4><div class=\"stanza\"><p class=\"stanza\">"
                       "Строка один<br/>Строка два</p></div></div>"));
  EXPECT_TRUE(contains(s3, "<p class=\"empty-line\">"));
  EXPECT_TRUE(contains(s3, "<a href=\"http://example.com/?a=1&amp;b=2\">наружу</a>"));
}

TEST(Fb2ToEpub, ResolvesNoteLinksIntoTheNotesFile) {
  StringInput input(sampleBook(LONG_TEXT));
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  EXPECT_TRUE(contains(out.files["OEBPS/s2.xhtml"], "<a href=\"s4.xhtml#n1\"><sup>[1]</sup></a>"));

  const std::string& notes = out.files["OEBPS/s4.xhtml"];
  EXPECT_TRUE(contains(notes, "<h1 class=\"title\">Примечания</h1>"));
  EXPECT_TRUE(contains(notes, "<div class=\"section\" id=\"n1\"><p class=\"note-title\">1</p><p>Текст сноски</p>"));
}

TEST(Fb2ToEpub, RaisesNoteMarkers) {
  StringInput input(
      "<FictionBook xmlns:l=\"x\"><body><section><p>слово<a l:href=\"#n1\" l:type=\"simple\" type=\"note\">2</a>, "
      "<sup><a l:href=\"#n1\" type=\"note\">3</a></sup>, <a l:href=\"#nx\" type=\"note\">4</a>, "
      "<a l:href=\"#n1\">ссылка</a></p></section></body><body name=\"notes\"><section id=\"n1\"><p>сноска</p>"
      "</section></body></FictionBook>");
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  // Already raised notes are not raised twice; a note with no target is raised without a link.
  EXPECT_TRUE(contains(out.files["OEBPS/s1.xhtml"],
                       "слово<a href=\"s2.xhtml#n1\"><sup>2</sup></a>, <sup><a href=\"s2.xhtml#n1\">3</a></sup>, "
                       "<sup>4</sup>, <a href=\"s2.xhtml#n1\">ссылка</a></p>"));
}

// Text a plain-text marker rule must leave alone, in any book.
const std::string LOOKALIKES =
    "<p>Win32, IPv6, Python3, mp3, HTML5, CSS3, DDR4 и COVID19. CaCO3 и Ca(OH)2. Ник Shadow77, массив x[1], "
    "ход Кf3. СО2, витамин К2, IQ5. В 2013 году, 11,4 или 16,1. Года2013. 1990-х. Глава 12. Р. e702–е770.</p>"
    "<p>H<sub>2</sub>O, 20<sup>th</sup>, <a l:href=\"http://x.org/r1\">www.region10.org</a>, <code>a[1]</code>, "
    "http://www.region10.org/r1 и [3] отдельно.</p>";

// calibre's FB2 of «Всё хорошо!»: source references as bare digits after the last word, editor's notes
// as glued "[N]", both numbered in runs, with no links or ids.
std::string calibreLikeBook(const std::string& extra = "") {
  return "<FictionBook xmlns:l=\"x\"><body><section>"
         "<p>на пару часов1. По данным СВДС2, «Спокойная и уверенная»3, в сна)4. Конец взрослым?»5</p>"
         "<p>Проведут скрининг[1]. В возрасте[2] — и <emphasis>слово</emphasis>6. Обрезания[3], выписки[4], "
         "контактах[5]. Заболевших 86 человек[6]<sup>, </sup>7.</p>"
         "<p><strong>[1]</strong> Неонатальный скрининг. <strong>2.</strong> Список</p>" +
         LOOKALIKES + extra + "</section></body></FictionBook>";
}

TEST(Fb2ToEpub, RaisesNoteMarkersLeftAsPlainText) {
  const std::string doc = calibreLikeBook();
  for (const size_t chunk : {size_t{1}, size_t{7}, doc.size()}) {
    StringInput input(doc, chunk);
    MapOutput out;
    Fb2ToEpub converter;
    ASSERT_TRUE(converter.convert(input, out));
    const std::string& s1 = out.files["OEBPS/s1.xhtml"];
    EXPECT_TRUE(
        contains(s1,
                 "<p>на пару часов<sup>1</sup>. По данным СВДС<sup>2</sup>, «Спокойная и уверенная»<sup>3</sup>, "
                 "в сна)<sup>4</sup>. Конец взрослым?»<sup>5</sup></p>"))
        << chunk << "\n"
        << s1;
    EXPECT_TRUE(contains(s1,
                         "<p>Проведут скрининг<sup>[1]</sup>. В возрасте<sup>[2]</sup> — и <em>слово</em><sup>6</sup>. "
                         "Обрезания<sup>[3]</sup>, выписки<sup>[4]</sup>, контактах<sup>[5]</sup>. Заболевших 86 "
                         "человек<sup>[6]</sup><sup>, </sup><sup>7</sup>.</p>"))
        << chunk;
    // Labels opening a note or a list item, look-alikes and digits already set apart stay as they are.
    EXPECT_TRUE(contains(s1, "<p><strong>[1]</strong> Неонатальный скрининг. <strong>2.</strong> Список</p>"));
    std::string lookalikes = LOOKALIKES;
    for (size_t at; (at = lookalikes.find("l:href")) != std::string::npos;) lookalikes.replace(at, 6, "href");
    EXPECT_TRUE(contains(s1, lookalikes)) << chunk << "\n" << s1;
    EXPECT_TRUE(wellFormed(s1));
  }
}

TEST(Fb2ToEpub, LeavesDigitsAloneInOrdinaryBooks) {
  // A book with real note links raises those and nothing else.
  StringInput linked(calibreLikeBook("<p>сноска<a l:href=\"#n1\" type=\"note\">[1]</a></p>"));
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(linked, out));
  const std::string& s1 = out.files["OEBPS/s1.xhtml"];
  EXPECT_TRUE(contains(s1, "<p>на пару часов1. По данным СВДС2, «Спокойная и уверенная»3, в сна)4."));
  EXPECT_TRUE(contains(s1, "Проведут скрининг[1]. В возрасте[2]"));
  EXPECT_TRUE(contains(s1, "<sup>[1]</sup>"));  // the note link

  // Without a run of numbered markers, glued digits are ordinary text.
  StringInput plain("<FictionBook><body><section><p>на пару часов1, слово7, скрининг[1] и [2]. Win32, Кf3.</p>" +
                    LOOKALIKES.substr(0, LOOKALIKES.find("</p>") + 4) + "</section></body></FictionBook>");
  MapOutput plainOut;
  Fb2ToEpub plainConverter;
  ASSERT_TRUE(plainConverter.convert(plain, plainOut));
  EXPECT_FALSE(contains(plainOut.files["OEBPS/s1.xhtml"], "<sup>"));
}

TEST(Fb2ToEpub, BuildsNestedTocWithAnchors) {
  StringInput input(sampleBook(LONG_TEXT));
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  const std::string& ncx = out.files["OEBPS/toc.ncx"];
  EXPECT_TRUE(contains(ncx,
                       "<navMap><navPoint id=\"n1\" playOrder=\"1\"><navLabel><text>Тестовая книга</text></navLabel>"
                       "<content src=\"cover.xhtml\"/></navPoint>"
                       "<navPoint id=\"n2\" playOrder=\"2\"><navLabel><text>Часть первая</text></navLabel>"
                       "<content src=\"s2.xhtml\"/>"
                       "<navPoint id=\"n3\" playOrder=\"3\"><navLabel><text>Глава 1</text></navLabel>"
                       "<content src=\"s2.xhtml\"/></navPoint>"
                       "<navPoint id=\"n4\" playOrder=\"4\"><navLabel><text>Глава 2</text></navLabel>"
                       "<content src=\"s3.xhtml\"/></navPoint></navPoint>"
                       "<navPoint id=\"n5\" playOrder=\"5\"><navLabel><text>Примечания</text></navLabel>"
                       "<content src=\"s4.xhtml\"/></navPoint></navMap>"))
      << ncx;
  // The poem's title is not a chapter.
  EXPECT_FALSE(contains(ncx, "Стих"));
}

TEST(Fb2ToEpub, KeepsConsecutiveTitlesOnOnePage) {
  // The reader breaks the page before every TOC anchor: a chapter opening right under its part's
  // title shares the part's anchor, while a chapter after text keeps its own.
  StringInput input(
      "<FictionBook><body><section><p>до</p></section><section id=\"part\"><title><p>Часть</p></title>"
      "<section id=\"book\"><title><p>Книга</p></title><section id=\"ch1\"><title><p>Глава 1</p></title>"
      "<p>текст</p></section><section id=\"ch2\"><title><p>Глава 2</p></title><p>текст</p></section>"
      "</section></section><section id=\"next\"><epigraph><p>эпиграф</p></epigraph>"
      "<section id=\"ch3\"><title><p>Глава 3</p></title><p>текст</p></section></section></body></FictionBook>");
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  const std::string& ncx = out.files["OEBPS/toc.ncx"];
  EXPECT_TRUE(contains(ncx, "<text>Часть</text></navLabel><content src=\"s2.xhtml\"/>")) << ncx;
  EXPECT_TRUE(contains(ncx, "<text>Книга</text></navLabel><content src=\"s2.xhtml\"/>"));
  EXPECT_TRUE(contains(ncx, "<text>Глава 1</text></navLabel><content src=\"s2.xhtml\"/>"));
  EXPECT_TRUE(contains(ncx, "<text>Глава 2</text></navLabel><content src=\"s2.xhtml#ch2\"/>"));
  EXPECT_TRUE(contains(ncx, "<text>Глава 3</text></navLabel><content src=\"s3.xhtml#ch3\"/>"));
  // Ids stay in place for links.
  EXPECT_TRUE(contains(out.files["OEBPS/s2.xhtml"], "<div class=\"section\" id=\"ch1\">"));
}

TEST(Fb2ToEpub, KeepsDeepTitlesAtTextSize) {
  StringInput input(
      "<FictionBook><body><section><section><section><section><title><p>4</p></title><poem><title><p>П</p>"
      "</title><stanza><v>в</v></stanza></poem></section></section></section></section></body></FictionBook>");
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  const std::string& s1 = out.files["OEBPS/s1.xhtml"];
  EXPECT_TRUE(contains(s1, "<h4 class=\"title\">4</h4><div class=\"poem\"><h4 class=\"title\">П</h4>"));
  EXPECT_TRUE(wellFormed(s1));
}

// As calibre writes an FB2: no <title>s, sections opening with bold lines instead.
const std::string BOLD_HEADED =
    "<FictionBook><body>"
    "<section><p><strong>ВВЕДЕНИЕ</strong></p><p>текст</p></section>"
    "<section><empty-line/><p><strong>Часть первая</strong></p><p><strong>ПЕРВЫЕ ДНИ</strong></p><p>о части</p>"
    "<section><p><strong>Глава 1</strong></p><p><strong>«ПЕРВЫЕ» ТРИ ДНЯ?..</strong></p><p>текст</p></section>"
    "<section><p><strong>Глава 2</strong></p><p><strong>Дома</strong></p><p>текст</p></section>"
    "<section><p><strong>Глава 3?</strong></p><p><strong>ДА? НЕТ!</strong></p><p>текст</p></section></section>"
    "<section><p><strong>Часть вторая</strong></p>"
    "<section><p><strong>Глава 4</strong></p><p>текст</p></section></section>"
    "<section><p><strong>Не заголовок.</strong></p><p>текст</p></section>"
    "<section><p><strong>Не</strong> заголовок</p></section>"
    "<section><p><strong>Со <a l:href=\"#n1\" type=\"note\">сноской</a></strong></p></section>"
    "<section><p><strong>Один</strong></p><p><strong>Два</strong></p><p><strong>Три</strong></p></section>"
    "</body><body name=\"notes\"><section id=\"n1\"><p><strong>Сноска</strong></p><p>текст</p></section></body>"
    "</FictionBook>";

TEST(Fb2ToEpub, TakesBoldOpeningLinesForMissingTitles) {
  StringInput input(BOLD_HEADED);
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  EXPECT_EQ(out.files["OEBPS/toc.ncx"].substr(out.files["OEBPS/toc.ncx"].find("<navMap>")),
            "<navMap><navPoint id=\"n1\" playOrder=\"1\"><navLabel><text>ВВЕДЕНИЕ</text></navLabel>"
            "<content src=\"s1.xhtml\"/></navPoint>"
            "<navPoint id=\"n2\" playOrder=\"2\"><navLabel><text>Часть первая. Первые дни</text></navLabel>"
            "<content src=\"s2.xhtml\"/>"
            "<navPoint id=\"n3\" playOrder=\"3\"><navLabel><text>Глава 1. «Первые» три дня?..</text></navLabel>"
            "<content src=\"s2.xhtml#fb2s3\"/></navPoint>"
            "<navPoint id=\"n4\" playOrder=\"4\"><navLabel><text>Глава 2 · Дома</text></navLabel>"
            "<content src=\"s2.xhtml#fb2s4\"/></navPoint>"
            "<navPoint id=\"n5\" playOrder=\"5\"><navLabel><text>Глава 3? Да? Нет!</text></navLabel>"
            "<content src=\"s2.xhtml#fb2s5\"/></navPoint></navPoint>"
            "<navPoint id=\"n6\" playOrder=\"6\"><navLabel><text>Часть вторая</text></navLabel>"
            "<content src=\"s3.xhtml\"/>"
            // Right under its part's title, as with real titles: no page break between them.
            "<navPoint id=\"n7\" playOrder=\"7\"><navLabel><text>Глава 4</text></navLabel>"
            "<content src=\"s3.xhtml\"/></navPoint></navPoint></navMap></ncx>");
  // Set as titles are, centred by the heading style.
  EXPECT_TRUE(contains(out.files["OEBPS/s2.xhtml"],
                       "<p class=\"empty-line\">&#160;</p><h2 class=\"title\"><strong>Часть первая</strong><br/>"
                       "<strong>ПЕРВЫЕ ДНИ</strong></h2><p>о части</p>"));
  EXPECT_TRUE(contains(out.files["OEBPS/s2.xhtml"],
                       "<h3 class=\"title\"><strong>Глава 1</strong><br/><strong>«ПЕРВЫЕ» ТРИ ДНЯ?..</strong></h3>"));
  // A sentence, a line part bold, a line with a link, a list of bold lines and a note stay text.
  EXPECT_TRUE(contains(out.files["OEBPS/s4.xhtml"], "<p><strong>Не заголовок.</strong></p>"));
  EXPECT_TRUE(contains(out.files["OEBPS/s5.xhtml"], "<p><strong>Не</strong> заголовок</p>"));
  EXPECT_TRUE(contains(out.files["OEBPS/s6.xhtml"], "<p><strong>Со "));
  EXPECT_TRUE(contains(out.files["OEBPS/s7.xhtml"],
                       "<p><strong>Один</strong></p><p><strong>Два</strong></p><p><strong>Три</strong></p>"));
  EXPECT_TRUE(contains(out.files["OEBPS/s8.xhtml"], "<p><strong>Сноска</strong></p>"));
  for (const auto& file : out.files) {
    if (file.first.find(".xhtml") != std::string::npos) EXPECT_TRUE(wellFormed(file.second)) << file.first;
  }
}

TEST(Fb2ToEpub, LeavesABoldTableOfContentsAlone) {
  // The book's own contents page: only its heading opens it in bold.
  StringInput input(
      "<FictionBook><body><section><p><strong>ОГЛАВЛЕНИЕ</strong></p><p>Введение</p><empty-line/>"
      "<p><strong>Часть первая</strong></p><p><strong>ПЕРВЫЕ ДНИ</strong></p><p>Глава 1</p><p>Глава 2</p>"
      "<p><strong>Часть вторая</strong></p><p>Глава 3</p></section>"
      "<section><p><strong>ВВЕДЕНИЕ</strong></p><p>текст</p></section></body></FictionBook>");
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  const std::string& ncx = out.files["OEBPS/toc.ncx"];
  EXPECT_TRUE(contains(ncx,
                       "<text>ОГЛАВЛЕНИЕ</text></navLabel><content src=\"s1.xhtml\"/></navPoint>"
                       "<navPoint id=\"n2\" playOrder=\"2\"><navLabel><text>Введение</text>"))
      << ncx;
  EXPECT_FALSE(contains(ncx, "Часть"));
  EXPECT_TRUE(contains(out.files["OEBPS/s1.xhtml"],
                       "<h2 class=\"title\"><strong>ОГЛАВЛЕНИЕ</strong></h2><p>Введение</p>"
                       "<p class=\"empty-line\">&#160;</p><p><strong>Часть первая</strong></p>"
                       "<p><strong>ПЕРВЫЕ ДНИ</strong></p>"));
}

TEST(Fb2ToEpub, NamesThePagesBeforeTheFirstBoldTitle) {
  StringInput input(
      "<FictionBook><description><title-info><book-title>Книга</book-title></title-info></description><body>"
      "<section><p>Автор</p></section><section><p><strong>ВВЕДЕНИЕ</strong></p><p>текст</p></section></body>"
      "</FictionBook>");
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  EXPECT_TRUE(contains(out.files["OEBPS/toc.ncx"],
                       "<navMap><navPoint id=\"n1\" playOrder=\"1\"><navLabel><text>Книга</text></navLabel>"
                       "<content src=\"s1.xhtml\"/></navPoint><navPoint id=\"n2\" playOrder=\"2\"><navLabel>"
                       "<text>ВВЕДЕНИЕ</text></navLabel><content src=\"s2.xhtml\"/></navPoint></navMap>"))
      << out.files["OEBPS/toc.ncx"];
}

// The TOC as "depth label" lines.
std::string outline(const std::string& ncx) {
  std::string out;
  int depth = 0;
  for (size_t at = ncx.find("<navMap>"); at < ncx.size();) {
    if (ncx.compare(at, 10, "<navPoint ") == 0) {
      depth++;
      const size_t text = ncx.find("<text>", at) + 6;
      out += std::to_string(depth) + " " + ncx.substr(text, ncx.find("</text>", text) - text) + "\n";
      at = text;
    } else if (ncx.compare(at, 11, "</navPoint>") == 0) {
      depth--;
      at += 11;
    } else {
      at++;
    }
  }
  return out;
}

std::string boldTitledBook(const std::vector<std::string>& headings) {
  std::string book = "<FictionBook><body>";
  for (const std::string& heading : headings) {
    book += "<section>";
    for (size_t start = 0, end; start <= heading.size(); start = end + 1) {
      end = std::min(heading.find('|', start), heading.size());
      book += "<p><strong>" + heading.substr(start, end - start) + "</strong></p>";
    }
    book += "<p>текст</p></section>";
  }
  return book + "</body></FictionBook>";
}

TEST(Fb2ToEpub, NestsTheChaptersOfAFlatBoldTitledBook) {
  // calibre leaves parts and chapters as sibling sections.
  StringInput input(boldTitledBook({"ВВЕДЕНИЕ", "Часть первая|ПЕРВЫЕ ДНИ", "Глава 1|ПЕРВЫЕ ТРИ ДНЯ", "Глава 2",
                                    "Книга II", "Глава 3", "ЭПИЛОГ", "Глава 4", "Part One", "Chapter 1"}));
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  EXPECT_EQ(outline(out.files["OEBPS/toc.ncx"]),
            "1 ВВЕДЕНИЕ\n1 Часть первая. Первые дни\n2 Глава 1. Первые три дня\n2 Глава 2\n1 Книга II\n2 Глава 3\n"
            "1 ЭПИЛОГ\n1 Глава 4\n1 Part One\n2 Chapter 1\n");

  // Chapters numbered anew after another heading repeat the list inside it, as a bibliography by
  // chapter does: left out with their sections, the files themselves stay in the book.
  StringInput notes(boldTitledBook({"Часть 1", "Глава 1", "Глава 2", "БИБЛИОГРАФИЯ", "Глава 1. Первые дни",
                                    "Глава 2. Дома", "ПРИМЕЧАНИЯ", "Глава 1", "ПОСЛЕСЛОВИЕ", "Глава 3"}));
  MapOutput notesOut;
  ASSERT_TRUE(converter.convert(notes, notesOut));
  const std::string& notesNcx = notesOut.files["OEBPS/toc.ncx"];
  EXPECT_EQ(outline(notesNcx), "1 Часть 1\n2 Глава 1\n2 Глава 2\n1 БИБЛИОГРАФИЯ\n1 ПРИМЕЧАНИЯ\n1 ПОСЛЕСЛОВИЕ\n1 Глава 3\n");
  EXPECT_TRUE(contains(notesNcx, "playOrder=\"7\"><navLabel><text>Глава 3</text>"));
  EXPECT_EQ(notesOut.files.count("OEBPS/s5.xhtml"), 1u);
  StringInput sectioned(
      "<FictionBook><body><section><p><strong>Глава 1</strong></p><p>т</p></section>"
      "<section><p><strong>Библиография</strong></p><p>т</p></section><section><p><strong>Глава 1</strong></p>"
      "<p>т</p><section><p><strong>Статьи</strong></p><p>т</p></section></section>"
      "<section><p><strong>Благодарности</strong></p><p>т</p></section></body></FictionBook>");
  MapOutput sectionedOut;
  ASSERT_TRUE(converter.convert(sectioned, sectionedOut));
  EXPECT_EQ(outline(sectionedOut.files["OEBPS/toc.ncx"]), "1 Глава 1\n1 Библиография\n1 Благодарности\n");

  // A chapter moved in takes its own sections along.
  StringInput sections(
      "<FictionBook><body><section><p><strong>Часть первая</strong></p></section>"
      "<section><p><strong>Глава 1</strong></p><p>т</p><section><p><strong>Раздел 1.1</strong></p><p>т</p>"
      "<section><p><strong>Пункт</strong></p><p>т</p></section></section><section><p><strong>Раздел 1.2</strong>"
      "</p><p>т</p></section></section><section><p><strong>Глава "
      "2</strong></p><p>т</p></section></body></FictionBook>");
  MapOutput sectionsOut;
  ASSERT_TRUE(converter.convert(sections, sectionsOut));
  EXPECT_EQ(outline(sectionsOut.files["OEBPS/toc.ncx"]),
            "1 Часть первая\n2 Глава 1\n3 Раздел 1.1\n4 Пункт\n3 Раздел 1.2\n2 Глава 2\n");

  // Real titles keep the book's own structure.
  StringInput titled(
      "<FictionBook><body><section><title><p>Часть первая</p></title><p>т</p></section>"
      "<section><title><p>Глава 1</p></title><p>т</p></section></body></FictionBook>");
  MapOutput titledOut;
  ASSERT_TRUE(converter.convert(titled, titledOut));
  EXPECT_EQ(outline(titledOut.files["OEBPS/toc.ncx"]), "1 Часть первая\n1 Глава 1\n");
}

TEST(Fb2ToEpub, CasesTocLabelsAsTheBooksContentsPage) {
  // The contents page comes last here; listed with page numbers, a part's name in capitals.
  const std::string contents =
      "<section><p><strong>Содержание</strong></p><p>Введение ........ 5</p><p><strong>Часть первая</strong></p>"
      "<p>ПЕРВЫЕ ДНИ</p><p>Глава 14. Маленькие Эйнштейны против телевизора 245</p><p>Глава 3. Сказано кратко</p>"
      "</section></body>";
  std::string book =
      boldTitledBook({"ВВЕДЕНИЕ", "Часть первая|ПЕРВЫЕ ДНИ", "Глава 14|МАЛЕНЬКИЕ ЭЙНШТЕЙНЫ ПРОТИВ ТЕЛЕВИЗОРА",
                      "Глава 15|ВЕЛИКИЙ НОВГОРОД", "КРАТКО"});
  book.replace(book.find("</body>"), 7, contents);
  StringInput input(book);
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  // Not listed, or listed in capitals: sentence case. A match inside a longer title: as it is.
  EXPECT_EQ(outline(out.files["OEBPS/toc.ncx"]),
            "1 Введение\n1 Часть первая. Первые дни\n2 Глава 14. Маленькие Эйнштейны против телевизора\n"
            "2 Глава 15. Великий новгород\n1 КРАТКО\n1 Содержание\n");

  // Only the page's first MAX_CONTENTS_LINES lines are read.
  std::string longContents = "<section><p><strong>ОГЛАВЛЕНИЕ</strong></p>";
  for (size_t i = 0; i < Fb2ToEpub::MAX_CONTENTS_LINES; i++) longContents += "<p>Строка " + std::to_string(i) + "</p>";
  longContents += "<p>Глава 14. Маленькие Эйнштейны против телевизора</p></section>";
  StringInput longInput(boldTitledBook({"Глава 14|МАЛЕНЬКИЕ ЭЙНШТЕЙНЫ ПРОТИВ ТЕЛЕВИЗОРА"}).insert(19, longContents));
  MapOutput longOut;
  ASSERT_TRUE(converter.convert(longInput, longOut));
  EXPECT_TRUE(contains(longOut.files["OEBPS/toc.ncx"], "<text>Глава 14. Маленькие эйнштейны против телевизора</text>"));
}

TEST(Fb2ToEpub, KeepsBoldLinesAsTextInBooksWithTitles) {
  // One title anywhere and no bold line is a title: the book converts as if they were not bold.
  const std::string book =
      "<FictionBook><body><section><p><strong>Часть</strong></p><section id=\"ch1\"><title><p>Глава 1</p>"
      "</title><p>текст</p></section></section><section><p><strong>ПРОЛОГ</strong></p><p>текст</p></section>"
      "<section><title><p>Глава 2</p></title><p><strong>Жирный</strong></p><p>текст</p></section></body>"
      "</FictionBook>";
  std::string plain = book;
  for (size_t at; (at = plain.find("strong>")) != std::string::npos;) plain.replace(at, 6, "emphasis");
  StringInput boldInput(book), plainInput(plain);
  MapOutput bold, expected;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(boldInput, bold));
  ASSERT_TRUE(converter.convert(plainInput, expected));
  for (auto& file : expected.files) {
    for (size_t at; (at = file.second.find("em>")) != std::string::npos;) file.second.replace(at, 2, "strong");
  }
  EXPECT_EQ(bold.files, expected.files);
  EXPECT_TRUE(contains(bold.files["OEBPS/toc.ncx"], "<text>Глава 1</text></navLabel><content src=\"s1.xhtml#ch1\"/>"));
}

TEST(Fb2ToEpub, SplitsBoldTitledBooksAlikeInBothPasses) {
  // Long chapters and nested sections split the files; a mismatch fails the conversion.
  std::string book = "<FictionBook><body>";
  for (int part = 1; part <= 3; part++) {
    book += "<section><p><strong>Часть " + std::to_string(part) + "</strong></p>";
    for (int chapter = 1; chapter <= 4; chapter++) {
      book += "<section><p><strong>Глава " + std::to_string(chapter) + "</strong></p><p><strong>НАЗВАНИЕ</strong></p>";
      for (int i = 0; i < 4; i++) book += "<p>" + LONG_TEXT + "</p>";
      book += "</section>";
    }
    book += "</section>";
  }
  book += "</body></FictionBook>";
  StringInput input(book);
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  const std::string& ncx = out.files["OEBPS/toc.ncx"];
  size_t entries = 0;
  for (size_t at = 0; (at = ncx.find("<navPoint ", at)) != std::string::npos; at++) entries++;
  EXPECT_EQ(entries, 15u);
  EXPECT_TRUE(contains(ncx, "<text>Глава 4. Название</text>"));
}

TEST(Fb2ToEpub, LeavesNoteMarkersOutOfTocLabels) {
  StringInput input(
      "<FictionBook xmlns:l=\"x\"><body><section><title><p>5. Против академиков<a l:href=\"#n1\" "
      "type=\"note\">[31]</a></p></title><p>текст</p></section></body><body name=\"notes\">"
      "<section id=\"n1\"><p>сноска</p></section></body></FictionBook>");
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  EXPECT_TRUE(contains(out.files["OEBPS/toc.ncx"], "<text>5. Против академиков</text>"));
  // The heading keeps its marker and link.
  EXPECT_TRUE(contains(out.files["OEBPS/s1.xhtml"], "академиков<a href=\"s2.xhtml#n1\"><sup>[31]</sup></a></h2>"));
}

TEST(Fb2ToEpub, DecodesCoverAndDeclaresIt) {
  StringInput input(sampleBook("x"));
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  EXPECT_EQ(out.files["OEBPS/img0.jpg"], COVER_BYTES);
  EXPECT_EQ(out.files.count("OEBPS/img1.bmp"), 0u);

  const std::string& opf = out.files["OEBPS/content.opf"];
  EXPECT_TRUE(contains(opf, "<dc:title>Тестовая книга</dc:title>"));
  EXPECT_TRUE(contains(opf, "<dc:creator opf:role=\"aut\">Лев Николаевич Толстой</dc:creator>"));
  EXPECT_TRUE(contains(opf, "<dc:language>ru</dc:language>"));
  EXPECT_TRUE(contains(opf, "<meta name=\"cover\" content=\"img0\"/>"));
  EXPECT_TRUE(contains(opf, "<item id=\"img0\" href=\"img0.jpg\" media-type=\"image/jpeg\"/>"));
  EXPECT_TRUE(contains(opf, "<spine toc=\"ncx\"><itemref idref=\"cover\"/><itemref idref=\"s1\"/>"));
  EXPECT_TRUE(contains(out.files["OEBPS/cover.xhtml"], "<img src=\"img0.jpg\" alt=\"\"/>"));
}

TEST(Fb2ToEpub, SkipsTheCoverPageWhenTheBodyOpensWithTheCover) {
  // calibre's output: the <coverpage> image again as the body's first content.
  StringInput input(
      "<FictionBook xmlns:l=\"x\"><description><title-info><book-title>К</book-title>"
      "<coverpage><image l:href=\"#c.jpg\"/></coverpage></title-info></description>"
      "<body><section><p>\n    <image l:href=\"#c.jpg\"/></p></section><section><p>текст</p></section></body>"
      "<binary id=\"c.jpg\" content-type=\"image/jpeg\">" +
      COVER_BASE64 + "</binary></FictionBook>");
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  EXPECT_EQ(out.files.count("OEBPS/cover.xhtml"), 0u);
  EXPECT_TRUE(contains(out.files["OEBPS/s1.xhtml"], "<img src=\"img0.jpg\" alt=\"\"/>"));
  const std::string& opf = out.files["OEBPS/content.opf"];
  EXPECT_TRUE(contains(opf, "<meta name=\"cover\" content=\"img0\"/>"));
  EXPECT_FALSE(contains(opf, "cover.xhtml"));
  EXPECT_TRUE(contains(opf, "<spine toc=\"ncx\"><itemref idref=\"s1\"/>"));
  EXPECT_FALSE(contains(out.files["OEBPS/toc.ncx"], "cover.xhtml"));
  EXPECT_TRUE(wellFormed(opf));
}

std::string coverBook(const std::string& prefix, const std::string& binary, const bool binaryFirst,
                      const std::string& encoding = "utf-8") {
  const std::string body = "<body><section><p>текст</p></section></body>";
  return "<?xml version=\"1.0\" encoding=\"" + encoding + "\"?><FictionBook xmlns:" + prefix +
         "=\"http://www.w3.org/1999/xlink\"><description><title-info><book-title>T</book-title><coverpage>"
         "<image " +
         prefix + ":href=\"#cover.jpg\"/></coverpage></title-info></description>" +
         (binaryFirst ? binary + body : body + binary) + "</FictionBook>";
}

const std::string COVER_BINARY = "<binary id=\"cover.jpg\" content-type=\"image/jpeg\">" + COVER_BASE64 + "</binary>";

TEST(Fb2ToEpub, ReadsTheCoverWithoutConverting) {
  for (const std::string prefix : {"l", "xlink"}) {
    for (const bool binaryFirst : {false, true}) {
      const std::string doc = coverBook(
          prefix, "<binary id=\"other\" content-type=\"image/png\">AAAA</binary>" + COVER_BINARY, binaryFirst);
      for (const size_t chunk : {size_t{1}, size_t{7}, size_t{4096}}) {
        StringInput input(doc, chunk);
        MapOutput out;
        EXPECT_STREQ(Fb2ToEpub::readCover(input, out), "jpg") << prefix << binaryFirst << chunk;
        EXPECT_EQ(out.order, std::vector<std::string>{"cover.jpg"});
        EXPECT_EQ(out.files["cover.jpg"], COVER_BYTES);
        EXPECT_FALSE(out.open);
        // It stops after the cover's binary, before the body's text when that comes first.
        if (binaryFirst && chunk < 4096) EXPECT_LT(input.consumed, doc.find("<p>"));
      }
    }
  }
}

TEST(Fb2ToEpub, ReadsTheCoverOfAWindows1251Book) {
  StringInput input(coverBook("l", COVER_BINARY, false, "windows-1251"));
  MapOutput out;
  EXPECT_STREQ(Fb2ToEpub::readCover(input, out), "jpg");
  EXPECT_EQ(out.files["cover.jpg"], COVER_BYTES);
}

TEST(Fb2ToEpub, ReadsNoCoverWhenThereIsNone) {
  MapOutput out;
  const std::string noCoverpageDoc =
      "<FictionBook><description><title-info><book-title>T</book-title></title-info>"
      "</description><body>" +
      repeat("<p>текст</p>", 1000) + "</body>" + COVER_BINARY + "</FictionBook>";
  StringInput noCoverpage(noCoverpageDoc);
  EXPECT_EQ(Fb2ToEpub::readCover(noCoverpage, out), nullptr);
  // Without a <coverpage> it stops at the end of the header.
  EXPECT_LT(noCoverpage.consumed, noCoverpageDoc.find("<body>") + 16);
  StringInput missingBinary(
      coverBook("l", "<binary id=\"other.jpg\" content-type=\"image/jpeg\">AAAA</binary>", false));
  EXPECT_EQ(Fb2ToEpub::readCover(missingBinary, out), nullptr);
  StringInput gif(coverBook("l", "<binary id=\"cover.jpg\" content-type=\"image/gif\">R0lG</binary>", false));
  EXPECT_EQ(Fb2ToEpub::readCover(gif, out), nullptr);
  StringInput truncated(
      coverBook("l", COVER_BINARY, false).substr(0, coverBook("l", COVER_BINARY, false).find("</binary>")));
  EXPECT_EQ(Fb2ToEpub::readCover(truncated, out), nullptr);
  EXPECT_TRUE(out.order.empty() || out.order == std::vector<std::string>{"cover.jpg"});
}

TEST(Fb2ToEpub, WritesARepeatedBinaryIdOnceAsItsFirstBinary) {
  // A thumbnail after the full-size cover under the cover's id, as in a real book, then another image.
  const std::string doc =
      "<FictionBook xmlns:l=\"x\"><description><title-info><book-title>К</book-title>"
      "<coverpage><image l:href=\"#cover.jpg\"/></coverpage></title-info></description>"
      "<body><section><p>текст</p><image l:href=\"#pic.png\"/></section></body>" +
      COVER_BINARY +
      "<binary id=\"cover.jpg\" content-type=\"image/jpeg\">/9j/4HRodW1i</binary>"
      "<binary id=\"pic.png\" content-type=\"image/png\">iVBORw==</binary></FictionBook>";
  const std::vector<std::string> expected = {"mimetype",          "META-INF/container.xml", "OEBPS/style.css",
                                             "OEBPS/cover.xhtml", "OEBPS/s1.xhtml",         "OEBPS/img0.jpg",
                                             "OEBPS/img1.png",    "OEBPS/content.opf",      "OEBPS/toc.ncx"};
  for (const size_t chunk : {size_t{1}, size_t{7}}) {
    StringInput input(doc, chunk);
    MapOutput out;
    Fb2ToEpub converter;
    ASSERT_TRUE(converter.convert(input, out)) << chunk;
    EXPECT_EQ(out.order, expected) << chunk;
    EXPECT_EQ(out.files["OEBPS/img0.jpg"], COVER_BYTES) << chunk;
    EXPECT_EQ(out.files["OEBPS/img1.png"], "\x89PNG") << chunk;
    EXPECT_TRUE(contains(out.files["OEBPS/cover.xhtml"], "<img src=\"img0.jpg\" alt=\"\"/>")) << chunk;
    EXPECT_TRUE(contains(out.files["OEBPS/s1.xhtml"], "<img src=\"img1.png\" alt=\"\"/>")) << chunk;
    const std::string& opf = out.files["OEBPS/content.opf"];
    EXPECT_TRUE(contains(opf, "<item id=\"img0\" href=\"img0.jpg\" media-type=\"image/jpeg\"/>")) << chunk;
    EXPECT_TRUE(contains(opf, "<item id=\"img1\" href=\"img1.png\" media-type=\"image/png\"/>")) << chunk;
    EXPECT_FALSE(contains(opf, "img2")) << chunk;
    // The library's cover is the same first binary.
    StringInput coverInput(doc, chunk);
    MapOutput cover;
    EXPECT_STREQ(Fb2ToEpub::readCover(coverInput, cover), "jpg") << chunk;
    EXPECT_EQ(cover.files["cover.jpg"], COVER_BYTES) << chunk;
  }
}

TEST(Fb2ToEpub, InlineAndBlockImages) {
  StringInput input(
      "<FictionBook xmlns:l=\"x\"><body><section><image l:href=\"#a\"/><p>до <image l:href=\"#a\"/> после</p>"
      "<image l:href=\"#missing\"/></section></body><binary id=\"a\" content-type=\"image/png\">iVBO</binary>"
      "</FictionBook>");
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  const std::string& s1 = out.files["OEBPS/s1.xhtml"];
  EXPECT_TRUE(contains(s1, "<div class=\"image\"><img src=\"img0.png\" alt=\"\"/></div><p>до <img src=\"img0.png\""));
  EXPECT_FALSE(contains(s1, "missing"));
  EXPECT_TRUE(wellFormed(s1));
  // No <coverpage>: no cover page, and the TOC falls back to one entry.
  EXPECT_EQ(out.files.count("OEBPS/cover.xhtml"), 0u);
  EXPECT_TRUE(contains(out.files["OEBPS/toc.ncx"], "<content src=\"s1.xhtml\"/>"));
}

TEST(Fb2ToEpub, DecodesWindows1251) {
  // "Привет" and "Глава" in windows-1251.
  StringInput input(
      "<?xml version=\"1.0\" encoding=\"windows-1251\"?><FictionBook><description><title-info>"
      "<book-title>\xcf\xf0\xe8\xe2\xe5\xf2</book-title></title-info></description>"
      "<body><section><title><p>\xc3\xeb\xe0\xe2\xe0</p></title><p>\xcf\xf0\xe8\xe2\xe5\xf2</p></section></body>"
      "</FictionBook>");
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  EXPECT_EQ(converter.metadata().title, "Привет");
  EXPECT_TRUE(contains(out.files["OEBPS/s1.xhtml"], "<p>Привет</p>"));
  EXPECT_TRUE(contains(out.files["OEBPS/toc.ncx"], "<text>Глава</text>"));
}

TEST(Fb2ToEpub, StartsEveryTopLevelSectionOnANewPage) {
  // Short untitled front matter, as calibre writes it: each top-level section is a page of its own,
  // while one holding only whitespace is no page.
  StringInput input(
      "<FictionBook><body><section><p> "
      "</p></section><section><p>Титул</p></section><section><p>Посвящение</p></section>"
      "<section><p>Введение</p><section><p>Сцена</p></section></section></body>"
      "<body name=\"notes\"><section id=\"n1\"><p>1</p></section><section id=\"n2\"><p>2</p></section></body>"
      "</FictionBook>");
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  EXPECT_TRUE(contains(out.files["OEBPS/s1.xhtml"], "Титул"));
  EXPECT_TRUE(contains(out.files["OEBPS/s2.xhtml"], "Посвящение"));
  // A short nested section and short notes still share a file.
  EXPECT_TRUE(contains(out.files["OEBPS/s3.xhtml"], "<p>Введение</p><div class=\"section\" id=\"fb2s5\"><p>Сцена"));
  EXPECT_TRUE(contains(out.files["OEBPS/s4.xhtml"], "<p>1</p></div><div class=\"section\" id=\"n2\">"));
  EXPECT_EQ(out.files.count("OEBPS/s5.xhtml"), 0u);
}

TEST(Fb2ToEpub, SetsAStanzaAsOneParagraph) {
  StringInput input(
      "<FictionBook><body><section><poem><stanza><title><p>I</p></title><v>Мороз и <emphasis>солнце</emphasis>;"
      "</v><v id=\"v2\">день чудесный!</v><subtitle>*</subtitle><v>Ещё ты дремлешь</v></stanza>"
      "<stanza><v>Пора</v></stanza><v>вне строфы</v></poem></section></body></FictionBook>");
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  const std::string& s1 = out.files["OEBPS/s1.xhtml"];
  EXPECT_TRUE(contains(s1,
                       "<div class=\"stanza\"><h3 class=\"title\">I</h3><p class=\"stanza\">Мороз и <em>солнце</em>;"
                       "<br/><a id=\"v2\"></a>день чудесный!</p><h4 class=\"subtitle\">*</h4><p class=\"stanza\">Ещё "
                       "ты дремлешь</p></div>"
                       "<div class=\"stanza\"><p class=\"stanza\">Пора</p></div><p class=\"v\">вне строфы</p>"))
      << s1;
  EXPECT_TRUE(wellFormed(s1));
}

TEST(Fb2ToEpub, KeepsOddStanzasWellFormed) {
  const char* bodies[] = {
      "<poem><stanza><v>a<stanza><v>b</v></stanza></v><v>c</v></stanza></poem>",  // in a verse
      "<poem><stanza><v>a</v><stanza><v>b</v></stanza><v>c</v></stanza></poem>",  // in a stanza
      "<p>a<stanza><v>b</v></stanza>c</p><stanza><v>d</v><empty-line/><v>e</v></stanza>",
      "<title><p>a<stanza><v>b</v></stanza></p></title><stanza><title><p>c</p></title></stanza>",
  };
  for (const char* body : bodies) {
    StringInput input(std::string("<FictionBook><body><section>") + body + "</section></body></FictionBook>");
    MapOutput out;
    Fb2ToEpub converter;
    ASSERT_TRUE(converter.convert(input, out)) << body;
    const std::string& s1 = out.files["OEBPS/s1.xhtml"];
    EXPECT_TRUE(wellFormed(s1)) << body << "\n" << s1;
    EXPECT_TRUE(contains(s1, "b")) << s1;
  }
}

TEST(Fb2ToEpub, SetsSubtitlesAsHeadings) {
  StringInput input(
      "<FictionBook><body><section><p>до</p><subtitle>* * *</subtitle><p>после</p></section></body>"
      "</FictionBook>");
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  EXPECT_TRUE(contains(out.files["OEBPS/s1.xhtml"], "<p>до</p><h4 class=\"subtitle\">* * *</h4><p>после</p>"));
}

TEST(Fb2ToEpub, CapsRunsOfEmptyLines) {
  StringInput input("<FictionBook><body><section><p>Титул</p>" + repeat("<empty-line/>", 21) +
                    "<p>Москва</p><empty-line/><p>2020</p><empty-line/><empty-line/></section><section>" +
                    repeat("<empty-line/>", 3) + "<p>Посвящение</p></section></body></FictionBook>");
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  const std::string blank = "<p class=\"empty-line\">&#160;</p>";
  EXPECT_TRUE(
      contains(out.files["OEBPS/s1.xhtml"], "<p>Титул</p>" + blank + blank + "<p>Москва</p>" + blank + "<p>2020</p>"));
  // A new page keeps its own top spacing after a run that ended the page before.
  EXPECT_TRUE(contains(out.files["OEBPS/s2.xhtml"],
                       "<body><div class=\"section\" id=\"fb2s2\">" + blank + blank + "<p>Посвящение</p>"));
}

TEST(Fb2ToEpub, BoundsPagesForShortSections) {
  StringInput input("<FictionBook><body>" + repeat("<section><p>x</p></section>", 600) + "</body></FictionBook>",
                    65536);
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  size_t files = 0;
  for (const auto& [name, data] : out.files) {
    if (name.ends_with(".xhtml")) files++;
  }
  EXPECT_EQ(files, Fb2ToEpub::MAX_OWN_PAGE_FILES);
  EXPECT_TRUE(wellFormed(out.files["OEBPS/s512.xhtml"]));
}

TEST(Fb2ToEpub, SyntheticSectionIdsLeaveTheLinkTableAlone) {
  // Untitled, id-less sections used to fill the id table and drop real targets after them.
  StringInput input("<FictionBook xmlns:l=\"x\"><body><section><p><a l:href=\"#late\">ссылка</a></p>" +
                        repeat("<section><p>.</p></section>", Fb2ToEpub::MAX_IDS) +
                        "<p id=\"late\">цель</p></section></body></FictionBook>",
                    65536);
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  EXPECT_TRUE(contains(out.files["OEBPS/s1.xhtml"], "#late\">ссылка</a>"));
}

TEST(Fb2ToEpub, SplitsAnOversizedSectionBetweenParagraphs) {
  const std::string para = "<p>" + repeat("слово ", 200) + "</p>";  // ~2.4 KB of text
  StringInput input("<FictionBook><body><section><section><title><p>Одна</p></title>" + repeat(para, 100) +
                        "</section></section></body></FictionBook>",
                    4096);
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  int files = 0;
  for (const auto& [name, data] : out.files) {
    if (!name.ends_with(".xhtml")) continue;
    files++;
    EXPECT_TRUE(wellFormed(data)) << name;
  }
  EXPECT_GE(files, 3);
  EXPECT_TRUE(contains(out.files["OEBPS/s2.xhtml"], "<body><div class=\"section\"><div class=\"section\"><p>"));
}

TEST(Fb2ToEpub, KeepsWhatPrecedesAnXmlError) {
  std::string doc = sampleBook(LONG_TEXT);
  doc.resize(doc.find("Строка два"));
  doc += "<broken attr=>";
  StringInput input(doc);
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  ASSERT_EQ(out.files.count("OEBPS/s3.xhtml"), 1u);
  EXPECT_TRUE(contains(out.files["OEBPS/s3.xhtml"], "Строка один"));
  for (const auto& [name, data] : out.files) {
    if (name.ends_with(".xhtml") || name.ends_with(".opf") || name.ends_with(".ncx")) {
      EXPECT_TRUE(wellFormed(data)) << name << "\n" << data;
    }
  }
}

TEST(Fb2ToEpub, MetadataRejectsMalformedOrTruncatedDescription) {
  Fb2ToEpub::Metadata meta;
  StringInput malformed(
      "<FictionBook><description><title-info><book-title>Т</book-title><annotation><p>x</q></annotation>"
      "</title-info></description><body><p>текст</p></body></FictionBook>");
  EXPECT_FALSE(Fb2ToEpub::readMetadata(malformed, meta));
  StringInput truncated("<FictionBook><description><title-info><book-title>Т</book-title>");
  EXPECT_FALSE(Fb2ToEpub::readMetadata(truncated, meta));
}

TEST(Fb2ToEpub, BoundsMetadataOnCharacterBoundaries) {
  std::string authors;
  for (size_t i = 0; i < Fb2ToEpub::MAX_AUTHORS + 4; i++) authors += "<author><nickname>А</nickname></author>";
  StringInput input("<FictionBook><description><title-info>" + authors + "<book-title>1" + repeat("Ж", 1000) +
                        "</book-title></title-info></description></FictionBook>",
                    4096);
  Fb2ToEpub::Metadata meta;
  ASSERT_TRUE(Fb2ToEpub::readMetadata(input, meta));
  EXPECT_EQ(meta.title, "1" + repeat("Ж", 255));
  EXPECT_EQ(meta.authors.size(), Fb2ToEpub::MAX_AUTHORS);
}

TEST(Fb2ToEpub, TruncatesLongTocLabelsOnCharacterBoundaries) {
  StringInput input("<FictionBook><body><section><title><p>1" + repeat("Ж", 150) +
                    "</p></title><p>текст</p></section></body></FictionBook>");
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  const std::string& ncx = out.files["OEBPS/toc.ncx"];
  EXPECT_TRUE(wellFormed(ncx)) << ncx;
  EXPECT_TRUE(contains(ncx, "<text>1" + repeat("Ж", 99) + "</text>"));
}

TEST(Fb2ToEpub, EndsTheBookAtTheNestingLimit) {
  StringInput input("<FictionBook><body><section><p>до</p>" + repeat("<cite>", Fb2ToEpub::MAX_DEPTH) +
                        "<p>глубоко</p>" + repeat("</cite>", Fb2ToEpub::MAX_DEPTH) + "</section></body></FictionBook>",
                    4096);
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  const std::string& s1 = out.files["OEBPS/s1.xhtml"];
  EXPECT_TRUE(contains(s1, "<p>до</p>"));
  EXPECT_FALSE(contains(s1, "глубоко"));
  EXPECT_TRUE(wellFormed(s1));
}

TEST(Fb2ToEpub, EndsTheBookAtTheFileLimit) {
  StringInput input("<FictionBook>" + repeat("<body><p>x</p></body>", Fb2ToEpub::MAX_FILES + 10) + "</FictionBook>",
                    65536);
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  size_t files = 0;
  for (const auto& [name, data] : out.files) {
    if (name.ends_with(".xhtml")) files++;
  }
  EXPECT_EQ(files, Fb2ToEpub::MAX_FILES);
  EXPECT_TRUE(wellFormed(out.files["OEBPS/content.opf"]));
}

TEST(Fb2ToEpub, LinksToIdsPastTheLimitStayText) {
  std::string paragraphs;
  for (size_t i = 0; i < Fb2ToEpub::MAX_IDS; i++) paragraphs += "<p id=\"p" + std::to_string(i) + "\">.</p>";
  StringInput input(
      "<FictionBook xmlns:l=\"x\"><body><section><p><a l:href=\"#p1\">ранняя</a> <a l:href=\"#late\">"
      "поздняя</a></p>" +
          paragraphs +
          "</section></body><body name=\"notes\"><section id=\"late\"><p>сноска</p>"
          "</section></body></FictionBook>",
      65536);
  MapOutput out;
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, out));
  const std::string& s1 = out.files["OEBPS/s1.xhtml"];
  EXPECT_TRUE(contains(s1, "<a href=\"s1.xhtml#p1\">ранняя</a>"));
  EXPECT_TRUE(contains(s1, "</a> поздняя</p>"));
}

class MemoryFile : public StoredZipWriter::File {
 public:
  bool write(const uint8_t* p, size_t len) override {
    if (data.size() < pos + len) data.resize(pos + len);
    memcpy(&data[pos], p, len);
    pos += len;
    return true;
  }
  bool seek(uint32_t to) override {
    pos = to;
    return to <= data.size();
  }
  std::string data;
  size_t pos = 0;
};

uint32_t rd32(const std::string& s, size_t at) {
  return static_cast<uint8_t>(s[at]) | static_cast<uint8_t>(s[at + 1]) << 8 | static_cast<uint8_t>(s[at + 2]) << 16 |
         static_cast<uint32_t>(static_cast<uint8_t>(s[at + 3])) << 24;
}
uint16_t rd16(const std::string& s, size_t at) {
  return static_cast<uint16_t>(static_cast<uint8_t>(s[at]) | static_cast<uint8_t>(s[at + 1]) << 8);
}

struct ZipEntry {
  std::string name;
  std::string data;
};

// Reads entries through the central directory, checking each local header and CRC.
std::vector<ZipEntry> readZip(const std::string& zip) {
  std::vector<ZipEntry> entries;
  const size_t eocd = zip.size() - 22;
  EXPECT_EQ(rd32(zip, eocd), 0x06054b50u);
  const uint16_t count = rd16(zip, eocd + 10);
  size_t at = rd32(zip, eocd + 16);
  for (int i = 0; i < count; i++) {
    EXPECT_EQ(rd32(zip, at), 0x02014b50u);
    EXPECT_EQ(rd16(zip, at + 10), 0);  // stored
    const uint32_t crc = rd32(zip, at + 16);
    const uint32_t size = rd32(zip, at + 24);
    const uint16_t nameLen = rd16(zip, at + 28);
    const uint32_t local = rd32(zip, at + 42);
    ZipEntry e{zip.substr(at + 46, nameLen), ""};
    EXPECT_EQ(rd32(zip, local), 0x04034b50u);
    EXPECT_EQ(rd32(zip, local + 14), crc);
    EXPECT_EQ(rd32(zip, local + 22), size);
    e.data = zip.substr(local + 30 + rd16(zip, local + 26) + rd16(zip, local + 28), size);
    EXPECT_EQ(mz_crc32(0, reinterpret_cast<const uint8_t*>(e.data.data()), e.data.size()), crc) << e.name;
    entries.push_back(e);
    at += 46 + nameLen;
  }
  return entries;
}

TEST(StoredZipWriter, WritesReadableStoredEntries) {
  MemoryFile file;
  StoredZipWriter zip(file);
  const std::string big(10000, 'x');
  ASSERT_TRUE(zip.beginFile("mimetype"));
  ASSERT_TRUE(zip.write("application/epub+zip", 20));
  ASSERT_TRUE(zip.endFile());
  ASSERT_TRUE(zip.beginFile("OEBPS/big.txt"));
  ASSERT_TRUE(zip.write(big.data(), 5000));
  ASSERT_TRUE(zip.write(big.data(), 5000));
  ASSERT_TRUE(zip.endFile());
  ASSERT_TRUE(zip.finish());

  // EPUB requires the mimetype first and uncompressed, readable at a fixed offset.
  EXPECT_EQ(file.data.substr(30, 28), "mimetypeapplication/epub+zip");
  const auto entries = readZip(file.data);
  ASSERT_EQ(entries.size(), 2u);
  EXPECT_EQ(entries[1].name, "OEBPS/big.txt");
  EXPECT_EQ(entries[1].data, big);
}

TEST(StoredZipWriter, HoldsAConvertedBook) {
  StringInput input(sampleBook(LONG_TEXT));
  MemoryFile file;
  StoredZipWriter zip(file);
  Fb2ToEpub converter;
  ASSERT_TRUE(converter.convert(input, zip));
  ASSERT_TRUE(zip.finish());
  const auto entries = readZip(file.data);
  ASSERT_EQ(entries.size(), 11u);
  EXPECT_EQ(entries[0].name, "mimetype");
  EXPECT_EQ(entries[8].data, COVER_BYTES);
}

}  // namespace
