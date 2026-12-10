#include "text.hh"

#include <cstdint>
#include <cstdlib>

namespace af::detail {

const char* parseDouble(const char* first, const char* last, double& value) {
  const char* p = first;
  const auto digit = [&] { return p != last && *p >= '0' && *p <= '9'; };

  const bool negative = p != last && *p == '-';
  if (p != last && (*p == '-' || *p == '+')) ++p;

  // Collect the digits into an integer mantissa, value = mantissa * 10^exp10.
  // Digits beyond the 19 that always fit are dropped (`exact` records it).
  std::uint64_t mantissa = 0;
  int exp10 = 0;
  bool exact = true;
  const auto digits = [&](int exponentStep) {
    const char* start = p;
    for (; digit(); ++p) {
      if (mantissa <= (UINT64_MAX - 9) / 10) {
        mantissa = mantissa * 10 + static_cast<unsigned>(*p - '0');
        exp10 += exponentStep;
      } else {
        exact = false;
        exp10 += exponentStep + 1;
      }
    }
    return p - start;
  };
  auto count = digits(0);
  if (p != last && *p == '.') {
    ++p;
    count += digits(-1);
  }
  if (count == 0) return nullptr;

  // An exponent only counts if at least one digit follows the 'e'.
  if (p != last && (*p == 'e' || *p == 'E')) {
    const char* mark = p++;
    const bool negativeExponent = p != last && *p == '-';
    if (p != last && (*p == '-' || *p == '+')) ++p;
    if (digit()) {
      int exponent = 0;
      for (; digit(); ++p) {
        if (exponent < 100'000) exponent = exponent * 10 + (*p - '0');  // saturate: no overflow
      }
      exp10 += negativeExponent ? -exponent : exponent;
    } else {
      p = mark;
    }
  }

  // Fast path (Clinger): a mantissa below 2^53 and a power of ten up to 10^22
  // are both exact doubles, so one multiplication or division rounds
  // correctly. This covers what mesh files contain in practice.
  static constexpr double kPow10[] = {1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,
                                      1e8,  1e9,  1e10, 1e11, 1e12, 1e13, 1e14, 1e15,
                                      1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22};
  if (exact && mantissa <= (std::uint64_t{1} << 53) && exp10 >= -22 && exp10 <= 22) {
    const double magnitude = exp10 < 0 ? static_cast<double>(mantissa) / kPow10[-exp10]
                                       : static_cast<double>(mantissa) * kPow10[exp10];
    value = negative ? -magnitude : magnitude;
  } else {
    // Rare (17+ significant digits or extreme exponents): let strtod round.
    // It needs a terminated copy, and reads the same syntax as long as the C
    // locale is in effect, which the framework never changes.
    value = std::strtod(std::string(first, p).c_str(), nullptr);
  }
  return p;
}

void appendNumber(std::string& out, double value) {
  char buffer[32];  // the shortest round-trip form of a double has at most 24 characters
  const auto end = std::to_chars(buffer, buffer + sizeof buffer, value).ptr;
  out.append(buffer, end);
}

}  // namespace af::detail
