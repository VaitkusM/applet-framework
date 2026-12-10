// Internal: fast, allocation-free scanning and formatting of text formats.
#pragma once

#include <charconv>
#include <concepts>
#include <cstddef>
#include <string>
#include <string_view>

namespace af::detail {

/// Parses a decimal floating-point number ("-1", "2.5", ".5e-3", "+7.") at the
/// start of [first, last), correctly rounded. Returns the end of the number,
/// or nullptr if there is none. Unlike strtod it is independent of the locale,
/// needs no terminator, and does not accept hex, "inf" or "nan".
///
/// (std::from_chars for double would do, but is missing from the libc++ of
/// the macOS versions we support.)
const char* parseDouble(const char* first, const char* last, double& value);

/// Appends the shortest decimal representation that reads back as `value`.
void appendNumber(std::string& out, double value);

/// Cursor over a text buffer, for whitespace-separated formats.
class Scanner {
 public:
  explicit Scanner(std::string_view text) : pos_(text.data()), end_(text.data() + text.size()) {}

  /// The text not yet consumed.
  std::string_view rest() const { return {pos_, static_cast<std::size_t>(end_ - pos_)}; }

  /// Skips whitespace, including line ends.
  void skipSpace() {
    while (pos_ != end_ && isSpace(*pos_)) ++pos_;
  }

  /// True if only whitespace is left.
  bool atEnd() {
    skipSpace();
    return pos_ == end_;
  }

  /// Consumes and returns the rest of the current line, without its '\n' (a
  /// '\r' before it is kept: every consumer treats it as whitespace).
  std::string_view line() {
    const char* start = pos_;
    while (pos_ != end_ && *pos_ != '\n') ++pos_;
    const std::string_view result(start, static_cast<std::size_t>(pos_ - start));
    if (pos_ != end_) ++pos_;
    return result;
  }

  /// Skips whitespace, then consumes and returns the run of non-whitespace
  /// characters that follows; empty at the end of the text.
  std::string_view word() {
    skipSpace();
    const char* start = pos_;
    while (pos_ != end_ && !isSpace(*pos_)) ++pos_;
    return {start, static_cast<std::size_t>(pos_ - start)};
  }

  /// Skips whitespace, then consumes a number. Returns false, consuming
  /// nothing but the whitespace, if there is none or it does not fit `value`.
  bool parse(double& value) {
    skipSpace();
    const char* next = parseDouble(pos_, end_, value);
    if (next) pos_ = next;
    return next != nullptr;
  }
  template <std::integral T>
  bool parse(T& value) {
    skipSpace();
    // from_chars rejects an explicit plus sign.
    const char* start = pos_ != end_ && *pos_ == '+' ? pos_ + 1 : pos_;
    const auto [next, error] = std::from_chars(start, end_, value);
    if (error != std::errc()) return false;
    pos_ = next;
    return true;
  }

 private:
  static bool isSpace(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

  const char* pos_;
  const char* end_;
};

}  // namespace af::detail
