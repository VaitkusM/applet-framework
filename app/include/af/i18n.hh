// Interface texts in several languages.
//
// The texts of an interface are written in English in the code, wrapped in
// tr(); a table per language gives their translations, and the English text
// is the key.  A text without a translation is shown as it is, so an applet
// can be translated bit by bit, and English needs no table at all.
//
//   static constexpr std::pair<const char*, const char*> kHungarian[] = {
//       {"Degree", "Fokszám"},
//       {"Reset", "Alaphelyzet"},
//   };
//   af::addTranslations("hu", kHungarian);            // in setup()
//   ...
//   ImGui::SliderInt(af::trId("Degree"), &degree, 1, 9);   // in gui()
//   if (ImGui::Button(af::trId("Reset"))) reset();
//   ImGui::TextWrapped("%s", af::tr("Drag a control point."));
//
// The framework's own panels are written this way and come with a Hungarian
// table.  The language is "en" at start-up, or what the start-up option
// `lang` names (`?lang=hu` in the browser, `--lang=hu` on the desktop);
// scripts change it with the command "language.set".
//
// Texts are UTF-8.  The compact font of the interface has the letters of
// Western European languages only; what it lacks comes from a second font
// with a wide coverage, or the whole interface is set in that one
// (App::Config::font).
//
// Messages of errors (af::Error) and of the script commands are not
// translated: they are for the logs and for scripts as much as for the user.
#pragma once

#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace af {

// The language of the interface: an IETF-style code such as "en" (the
// default) or "hu".  Any code is taken; a language without a table shows the
// English texts.
void setLanguage(std::string_view code);
const std::string& language();

// The languages there is something to show in: "en", then those with a
// table, in alphabetical order.
std::vector<std::string> languages();

// Add translations for `language`: pairs of {English text, translation}.  A
// text that has a translation already gets the new one, so an applet can
// replace a wording of the framework.  The strings are copied.
void addTranslations(std::string_view language, std::span<const std::pair<const char*, const char*>> pairs);

// `text` in the current language; `text` itself if there is no translation.
// The pointer stays valid until translations are added (for ever if it is
// `text`).
const char* tr(const char* text);

// The same as a Dear ImGui label: "translation###text".  Dear ImGui tells its
// widgets and windows apart by their labels, and what follows "###" is all
// it looks at: the widget stays the same one — open, focused, where it was
// put — when the language changes.  The part after "###" is there in English
// too, so the two functions give different widgets: use this one for every
// label of a widget or window, tr() for what is only shown (plain text,
// tooltips, the items of a combo box).  The pointer stays valid until
// translations are added or the language changes.
const char* trId(const char* text);

}  // namespace af
