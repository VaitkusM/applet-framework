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

TEST_CASE("curvatureColor with a centre: green there, blue and red at the ends") {
  // A field from 0 up, shown over [0, 6] with the middle of the range green.
  const Range range{0, 6};
  CHECK(near(curvatureColor(0, range, 3), {0, 0, 1}));
  CHECK(near(curvatureColor(3, range, 3), {0, 1, 0}));
  CHECK(near(curvatureColor(6, range, 3), {1, 0, 0}));
  CHECK(near(curvatureColor(1.5, range, 3), {0, 1, 1}));  // halfway from the centre to the least: cyan
  CHECK(near(curvatureColor(4.5, range, 3), {1, 1, 0}));  // halfway to the largest: yellow
  CHECK(near(curvatureColor(-9, range, 3), {0, 0, 1}));
  CHECK(near(curvatureColor(99, range, 3), {1, 0, 0}));
  // The centre 0 is the map of a curvature.
  for (const double v : {-2.0, -0.7, 0.0, 1.3, 4.0}) CHECK(near(curvatureColor(v, {-2, 4}, 0), curvatureColor(v, {-2, 4})));
  // A range without width.
  CHECK(near(curvatureColor(1, {1, 1}, 1), {0, 1, 0}));
}

TEST_CASE("viridisColor runs from dark purple to yellow") {
  // The tabulated ends and middle of matplotlib's map.
  const auto close = [](const Vec3& a, const Vec3& b) { return (a - b).cwiseAbs().maxCoeff() < 0.02; };
  CHECK(close(viridisColor(0), {0.267004, 0.004874, 0.329415}));
  CHECK(close(viridisColor(0.5), {0.127568, 0.566949, 0.550556}));
  CHECK(close(viridisColor(1), {0.993248, 0.906157, 0.143936}));
  // Clamped, and within [0, 1] everywhere.
  CHECK(viridisColor(-3) == viridisColor(0));
  CHECK(viridisColor(7) == viridisColor(1));
  for (int k = 0; k <= 100; ++k) {
    const Vec3 c = viridisColor(k / 100.0);
    CHECK(c.minCoeff() >= 0);
    CHECK(c.maxCoeff() <= 1);
  }
}
