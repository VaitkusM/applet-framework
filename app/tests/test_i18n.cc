// Interface texts: the registry of translations.
#include <af/i18n.hh>

#include <doctest.h>

#include <algorithm>
#include <cstring>
#include <string>

namespace {

// The registry is one per program: every test leaves it in English.
struct English {
  ~English() { af::setLanguage("en"); }
};

bool has(const std::vector<std::string>& codes, const char* code) {
  return std::find(codes.begin(), codes.end(), code) != codes.end();
}

}  // namespace

TEST_CASE("a text without a translation is itself") {
  const English restore;
  const char* text = "No table has this text";
  CHECK(af::language() == "en");
  CHECK(af::tr(text) == text);  // the very pointer
  af::setLanguage("hu");
  CHECK(af::tr(text) == text);
  // A language nobody has translated anything into: taken, and shown in English.
  af::setLanguage("xx");
  CHECK(af::language() == "xx");
  CHECK(af::tr(text) == text);
  CHECK(std::string(af::tr("Shading")) == "Shading");
  CHECK_FALSE(has(af::languages(), "xx"));
}

TEST_CASE("translations are added, replaced and chosen by the language") {
  const English restore;
  static constexpr std::pair<const char*, const char*> kFirst[] = {{"Degree", "Fokszam"}, {"Reset", "Alaphelyzet"}};
  static constexpr std::pair<const char*, const char*> kSecond[] = {{"Degree", "Fokszám"}, {"Knots", "Csomók"}};
  static constexpr std::pair<const char*, const char*> kGerman[] = {{"Degree", "Grad"}};
  af::addTranslations("test-a", kFirst);
  af::addTranslations("test-b", kGerman);
  CHECK(std::string(af::tr("Degree")) == "Degree");  // English until told otherwise

  af::setLanguage("test-a");
  CHECK(std::string(af::tr("Degree")) == "Fokszam");
  CHECK(std::string(af::tr("Reset")) == "Alaphelyzet");
  // Added while the language is in use: the new wording replaces the old, the rest stays.
  af::addTranslations("test-a", kSecond);
  CHECK(std::string(af::tr("Degree")) == "Fokszám");
  CHECK(std::string(af::tr("Reset")) == "Alaphelyzet");
  CHECK(std::string(af::tr("Knots")) == "Csomók");

  af::setLanguage("test-b");
  CHECK(std::string(af::tr("Degree")) == "Grad");
  CHECK(std::string(af::tr("Reset")) == "Reset");
  af::setLanguage("en");
  CHECK(std::string(af::tr("Degree")) == "Degree");

  // The key is the text, not where it is stored.
  af::setLanguage("test-a");
  const std::string copy = "Degree";
  CHECK(std::string(af::tr(copy.c_str())) == "Fokszám");

  const std::vector<std::string> codes = af::languages();
  REQUIRE(codes.size() >= 4);
  CHECK(codes.front() == "en");
  CHECK(has(codes, "hu"));
  CHECK(has(codes, "test-a"));
  CHECK(std::is_sorted(codes.begin() + 1, codes.end()));
  CHECK(std::count(codes.begin(), codes.end(), "en") == 1);
}

TEST_CASE("a label keeps the English text as its identity") {
  const English restore;
  static constexpr std::pair<const char*, const char*> kTable[] = {{"Width", "Szélesség"}};
  af::addTranslations("test-c", kTable);
  CHECK(std::string(af::trId("Width")) == "Width###Width");
  CHECK(std::string(af::trId("Untranslated")) == "Untranslated###Untranslated");
  af::setLanguage("test-c");
  CHECK(std::string(af::trId("Width")) == "Szélesség###Width");
  CHECK(std::string(af::trId("Untranslated")) == "Untranslated###Untranslated");
  // The pointer is good for as long as the language and the tables are.
  const char* label = af::trId("Width");
  for (int i = 0; i < 100; ++i) af::trId(("filler " + std::to_string(i)).c_str());
  CHECK(af::trId("Width") == label);
  CHECK(std::string(label) == "Szélesség###Width");
  static constexpr std::pair<const char*, const char*> kBetter[] = {{"Width", "Vastagság"}};
  af::addTranslations("test-c", kBetter);
  CHECK(std::string(af::trId("Width")) == "Vastagság###Width");
}

TEST_CASE("the framework's own texts come with a Hungarian table") {
  const English restore;
  CHECK(has(af::languages(), "hu"));
  af::setLanguage("hu");
  CHECK(std::string(af::tr("Shading")) == "Árnyalás");
  CHECK(std::string(af::tr("Wireframe")) == "Drótváz");
  CHECK(std::string(af::tr("Density")) == "S\xC5\xB1r\xC5\xB1s\xC3\xA9g");  // UTF-8, whatever the compiler makes of this file
  CHECK(std::string(af::trId("Control net")) == "Kontrollháló###Control net");
  // A pattern keeps its place holders.
  for (const char* pattern : {"Show %s", "Internal error: %s", "Cannot load %s: %s"}) {
    const char* translated = af::tr(pattern);
    CAPTURE(pattern);
    CHECK(translated != pattern);
    const auto count = [](const char* text) {
      int n = 0;
      for (const char* at = std::strstr(text, "%s"); at; at = std::strstr(at + 2, "%s")) ++n;
      return n;
    };
    CHECK(count(translated) == count(pattern));
  }
  // An applet may prefer a wording of its own.
  static constexpr std::pair<const char*, const char*> kOwn[] = {{"Solid", "Kitöltött"}};
  af::addTranslations("hu", kOwn);
  CHECK(std::string(af::tr("Solid")) == "Kitöltött");
  static constexpr std::pair<const char*, const char*> kBack[] = {{"Solid", "Tömör"}};
  af::addTranslations("hu", kBack);
  CHECK(std::string(af::tr("Solid")) == "Tömör");
}
