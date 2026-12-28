// Colour maps. Colours are linear RGB triples with components in [0, 1].
#pragma once

#include "af/geom/types.hh"

namespace af {

/// HSV to RGB. `hueDegrees` in [0, 360] (0 = red, 120 = green, 240 = blue),
/// saturation `s` and value `v` in [0, 1].
Vec3 hsvToRgb(double hueDegrees, double s, double v);

/// Colour of a signed scalar (typically a curvature) on a rainbow scale that
/// is blue at range.min, green at 0 and red at range.max, linear in the hue on
/// each side of 0. `range` must satisfy min <= 0 <= max (see symmetricRange());
/// values outside it are clamped, and a side of zero width takes its end
/// colour — except that 0 itself is always green, so that a field that is 0
/// everywhere (range {0, 0}) is green. `value` must not be NaN.
///
/// `center` is the value that is green, in place of 0: with range.min <=
/// center <= range.max the scale is blue at range.min, green at `center` and
/// red at range.max. A field that has a least value (a distortion, say) takes
/// the middle of its range, and is then blue at that least value.
Vec3 curvatureColor(double value, Range range, double center = 0.0);

/// The "viridis" colour map of matplotlib at `t` in [0, 1] (clamped): dark
/// purple at 0, over blue and green to yellow at 1. A polynomial fit (by Matt
/// Zucker, public domain), within 0.02 of the tabulated map; the shader of
/// Shading::Field has the same.
Vec3 viridisColor(double t);

}  // namespace af
