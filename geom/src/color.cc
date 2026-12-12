#include "af/geom/color.hh"

#include <algorithm>
#include <cmath>

namespace af {

Vec3 hsvToRgb(double hueDegrees, double s, double v) {
  const double c = v * s;  // chroma
  const double h = hueDegrees / 60;
  const double x = c * (1 - std::abs(std::fmod(h, 2) - 1));
  const double m = v - c;
  switch (static_cast<int>(h) % 6) {  // 360 degrees wraps around to red
    case 0: return {c + m, x + m, m};
    case 1: return {x + m, c + m, m};
    case 2: return {m, c + m, x + m};
    case 3: return {m, x + m, c + m};
    case 4: return {x + m, m, c + m};
    default: return {c + m, m, x + m};
  }
}

Vec3 curvatureColor(double value, Range range) {
  // Zero is green whatever the range: also if the range is {0, 0}, as it is
  // for a field that vanishes everywhere (a flat surface).
  if (value == 0) return hsvToRgb(120, 1, 1);
  // Position of the value between 0 and the end of its side of the range.
  const double end = value < 0 ? range.min : range.max;
  const double a = end != 0 ? std::clamp(value / end, 0.0, 1.0) : 1.0;
  const double hue = value < 0 ? 120 + 120 * a : 120 - 120 * a;
  return hsvToRgb(hue, 1, 1);
}

}  // namespace af
