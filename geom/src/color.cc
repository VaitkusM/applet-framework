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

Vec3 curvatureColor(double value, Range range, double center) {
  // The centre is green whatever the range: also if the range is {0, 0}, as
  // it is for a field that vanishes everywhere (a flat surface).
  const double d = value - center;
  if (d == 0) return hsvToRgb(120, 1, 1);
  // Position of the value between the centre and the end of its side of the range.
  const double end = (d < 0 ? range.min : range.max) - center;
  const double a = end != 0 ? std::clamp(d / end, 0.0, 1.0) : 1.0;
  const double hue = d < 0 ? 120 + 120 * a : 120 - 120 * a;
  return hsvToRgb(hue, 1, 1);
}

Vec3 viridisColor(double t) {
  t = std::clamp(t, 0.0, 1.0);
  static const Vec3 c[] = {{0.2777273272234177, 0.005407344544966578, 0.3340998053353061},
                           {0.1050930431085774, 1.404613529898575, 1.384590162594685},
                           {-0.3308618287255563, 0.214847559468213, 0.09509516302823659},
                           {-4.634230498983486, -5.799100973351585, -19.33244095627987},
                           {6.228269936347081, 14.17993336680509, 56.69055260068105},
                           {4.776384997670288, -13.74514537774601, -65.35303263337234},
                           {-5.435455855934631, 4.645852612178535, 26.3124352495832}};
  Vec3 color = c[6];
  for (int k = 5; k >= 0; --k) color = c[k] + t * color;
  return color.cwiseMax(0.0).cwiseMin(1.0);
}

}  // namespace af
