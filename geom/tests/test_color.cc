#include "af/geom/color.hh"

#include <doctest.h>

using namespace af;

namespace {
bool near(const Vec3& a, const Vec3& b) { return (a - b).norm() < 1e-12; }
}  // namespace

TEST_CASE("hsvToRgb") {
  CHECK(near(hsvToRgb(0, 1, 1), {1, 0, 0}));
  CHECK(near(hsvToRgb(60, 1, 1), {1, 1, 0}));
  CHECK(near(hsvToRgb(120, 1, 1), {0, 1, 0}));
  CHECK(near(hsvToRgb(180, 1, 1), {0, 1, 1}));
  CHECK(near(hsvToRgb(240, 1, 1), {0, 0, 1}));
  CHECK(near(hsvToRgb(300, 1, 1), {1, 0, 1}));
  CHECK(near(hsvToRgb(360, 1, 1), {1, 0, 0}));
  CHECK(near(hsvToRgb(30, 1, 1), {1, 0.5, 0}));
  CHECK(near(hsvToRgb(200, 0, 0.7), {0.7, 0.7, 0.7}));    // no saturation: grey
  CHECK(near(hsvToRgb(240, 0.5, 0.8), {0.4, 0.4, 0.8}));  // pale, dark blue
}

TEST_CASE("curvatureColor runs from blue over green to red") {
  const Range range{-2, 4};
  CHECK(near(curvatureColor(-2, range), {0, 0, 1}));
  CHECK(near(curvatureColor(0, range), {0, 1, 0}));
  CHECK(near(curvatureColor(4, range), {1, 0, 0}));
  CHECK(near(curvatureColor(-1, range), {0, 1, 1}));  // halfway to min: cyan
  CHECK(near(curvatureColor(2, range), {1, 1, 0}));   // halfway to max: yellow
}

TEST_CASE("curvatureColor: zero is green, also in a range without width") {
  CHECK(near(curvatureColor(0, {0, 0}), {0, 1, 0}));  // a field that vanishes everywhere
  CHECK(near(curvatureColor(0, {0, 4}), {0, 1, 0}));
  CHECK(near(curvatureColor(0, {-2, 0}), {0, 1, 0}));
  CHECK(near(curvatureColor(-0.0, {0, 0}), {0, 1, 0}));
}

TEST_CASE("curvatureColor clamps values outside the range") {
  const Range range{-2, 4};
  CHECK(near(curvatureColor(-100, range), {0, 0, 1}));
  CHECK(near(curvatureColor(100, range), {1, 0, 0}));
  // A side of zero width has no gradient and shows its end colour.
  CHECK(near(curvatureColor(-1, {0, 4}), {0, 0, 1}));
  CHECK(near(curvatureColor(1, {-2, 0}), {1, 0, 0}));
}
