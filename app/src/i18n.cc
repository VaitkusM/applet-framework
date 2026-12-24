#include <af/i18n.hh>

#include "i18n_tables.hh"

#include <map>

namespace af {
namespace {

using Table = std::map<std::string, std::string, std::less<>>;  // English text -> translation

struct Registry {
  std::string language = "en";
  std::map<std::string, Table, std::less<>> tables;  // by language
  const Table* current = nullptr;                    // the table of `language`, if it has one
  Table labels;                                      // what trId() has made for the current language

  // The tables the framework ships are there from the start: a library has
  // no start-up code of its own to add them in.
  Registry() { add("hu", detail::hungarian()); }

  void add(std::string_view code, std::span<const std::pair<const char*, const char*>> pairs) {
    auto table = tables.find(code);
    if (table == tables.end()) table = tables.emplace(std::string(code), Table()).first;
    for (const auto& [text, translation] : pairs) table->second.insert_or_assign(text, translation);
    select();
  }
  void select() {
    const auto table = tables.find(language);
    current = table == tables.end() ? nullptr : &table->second;
    labels.clear();
  }
};

Registry& registry() {
  static Registry r;
  return r;
}

}  // namespace

void setLanguage(std::string_view code) {
  Registry& r = registry();
  r.language = code;
  r.select();
}

const std::string& language() { return registry().language; }

std::vector<std::string> languages() {
  std::vector<std::string> codes{"en"};
  for (const auto& [code, table] : registry().tables)
    if (code != "en") codes.push_back(code);
  return codes;
}

void addTranslations(std::string_view language, std::span<const std::pair<const char*, const char*>> pairs) {
  registry().add(language, pairs);
}

const char* tr(const char* text) {
  const Registry& r = registry();
  if (!r.current) return text;
  const auto entry = r.current->find(std::string_view(text));
  return entry == r.current->end() ? text : entry->second.c_str();
}

const char* trId(const char* text) {
  Registry& r = registry();
  auto label = r.labels.find(std::string_view(text));
  if (label == r.labels.end()) label = r.labels.emplace(text, std::string(tr(text)) + "###" + text).first;
  return label->second.c_str();
}

}  // namespace af
