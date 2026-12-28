#include "af/geom/curvature.hh"

#include "shapes.hh"

#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <utility>
#include <vector>

using namespace af;

namespace {

/// Mean and maximum of |values[v] - expected(v)|.
template <class Expected>
std::pair<double, double> errors(const std::vector<double>& values, Expected&& expected) {
  double sum = 0, worst = 0;
  for (std::size_t v = 0; v < values.size(); ++v) {
    const double error = std::abs(values[v] - expected(v));
    sum += error;
    worst = std::max(worst, error);
  }
  return {sum / static_cast<double>(values.size()), worst};
}

/// Integral of a per-vertex quantity: sum of value * A(v), A(v) being a third
/// of the area of the triangles at v.
double integral(const TriMesh& mesh, const std::vector<double>& values) {
  double sum = 0;
  for (const auto& t : mesh.triangles) {
    const double area =
        0.5 * (mesh.points[t[1]] - mesh.points[t[0]]).cross(mesh.points[t[2]] - mesh.points[t[0]]).norm();
    for (const Index v : t) sum += values[v] * area / 3;
  }
  return sum;
}

bool allFinite(const std::vector<double>& values) {
  return std::all_of(values.begin(), values.end(), [](double x) { return std::isfinite(x); });
}

}  // namespace

TEST_CASE("curvature of a sphere") {
  const double r = 2.5;
  const TriMesh mesh = test::icosphere(4, r);  // 5120 triangles
  const auto mean = meanCurvature(mesh);
  const auto gauss = gaussCurvature(mesh);

  // Relative errors. The barycentric vertex area A(v) is a consistent
  // estimate only where the mesh is regular: at the 12 vertices of valence 5
  // (the first 12, those of the icosahedron) both formulas are off by a
  // constant 14.6 % that no refinement removes.
  const auto check = [&](const std::vector<double>& values, double exact) {
    double sum = 0, worstRegular = 0, worstIrregular = 0;
    for (std::size_t v = 0; v < values.size(); ++v) {
      const double error = std::abs(values[v] / exact - 1);
      sum += error;
      double& worst = v < 12 ? worstIrregular : worstRegular;
      worst = std::max(worst, error);
    }
    CHECK(sum / static_cast<double>(values.size()) < 0.002);
    CHECK(worstRegular < 0.005);
    CHECK(worstIrregular < 0.15);
  };
  check(mean, 1 / r);
  check(gauss, 1 / (r * r));

  // Gauss-Bonnet holds exactly for the angle deficit: total curvature 4 pi.
  CHECK(integral(mesh, gauss) == doctest::Approx(4 * std::numbers::pi).epsilon(1e-12));
}

TEST_CASE("curvature has the sign of the orientation") {
  TriMesh mesh = test::icosphere(2, 1.0);
  for (auto& t : mesh.triangles) std::swap(t[1], t[2]);  // inside out
  const auto mean = meanCurvature(mesh);
  const auto gauss = gaussCurvature(mesh);
  CHECK(*std::max_element(mean.begin(), mean.end()) < -0.9);
  CHECK(*std::min_element(gauss.begin(), gauss.end()) > 0.9);
}

TEST_CASE("curvature of a torus") {
  const double R = 3, r = 1;
  const int nu = 144, nv = 72;
  const TriMesh mesh = test::torus(R, r, nu, nv);
  const auto mean = meanCurvature(mesh);
  const auto gauss = gaussCurvature(mesh);

  // Analytic values at tube angle v (outward normal; convex = positive).
  const auto tubeAngle = [&](std::size_t vertex) { return 2 * std::numbers::pi * static_cast<double>(vertex % nv) / nv; };
  const auto exactMean = [&](std::size_t vertex) {
    const double c = std::cos(tubeAngle(vertex));
    return (R + 2 * r * c) / (2 * r * (R + r * c));
  };
  const auto exactGauss = [&](std::size_t vertex) {
    const double c = std::cos(tubeAngle(vertex));
    return c / (r * (R + r * c));
  };

  const auto [meanH, worstH] = errors(mean, exactMean);
  CHECK(meanH < 0.0005);
  CHECK(worstH < 0.001);

  const auto [meanK, worstK] = errors(gauss, exactGauss);
  CHECK(meanK < 0.0005);
  CHECK(worstK < 0.001);

  // Elliptic on the outer equator, hyperbolic on the inner one.
  for (int i = 0; i < nu; i += 12) {
    const auto outer = static_cast<std::size_t>(i * nv), inner = outer + nv / 2;
    CHECK(gauss[outer] == doctest::Approx(1 / (r * (R + r))).epsilon(0.002));
    CHECK(gauss[inner] == doctest::Approx(-1 / (r * (R - r))).epsilon(0.002));
    CHECK(mean[outer] == doctest::Approx((R + 2 * r) / (2 * r * (R + r))).epsilon(0.002));
    CHECK(mean[inner] == doctest::Approx((R - 2 * r) / (2 * r * (R - r))).epsilon(0.002));
  }

  // Gauss-Bonnet: the total curvature of a torus vanishes.
  CHECK(std::abs(integral(mesh, gauss)) < 1e-10);
}

TEST_CASE("curvature of a cube sits in its edges and corners") {
  const TriMesh mesh = test::cube();
  // Each of the 12 edges has dihedral angle pi/2 and length 1 and counts for
  // both ends, face diagonals are flat: integral of H = 2 * 12 * (pi/2) / 4.
  CHECK(integral(mesh, meanCurvature(mesh)) == doctest::Approx(3 * std::numbers::pi));
  CHECK(integral(mesh, gaussCurvature(mesh)) == doctest::Approx(4 * std::numbers::pi));
}

TEST_CASE("curvature on an open mesh") {
  constexpr int n = 21;
  const auto isBoundary = [](std::size_t v) {
    const std::size_t i = v / n, j = v % n;
    return i == 0 || j == 0 || i == n - 1u || j == n - 1u;
  };

  SUBCASE("a flat grid has no curvature") {
    const TriMesh mesh = test::heightField(n, [](double, double) { return 0.0; });
    for (const double h : meanCurvature(mesh)) CHECK(h == 0);
    for (const double k : gaussCurvature(mesh)) CHECK(std::abs(k) < 1e-9);
  }

  SUBCASE("a curved grid: finite everywhere, no Gauss curvature on the boundary") {
    // A cap that is convex seen from +z, where the normals point.
    const TriMesh mesh =
        test::heightField(n, [](double x, double y) { return -0.5 * ((x - 0.5) * (x - 0.5) + (y - 0.5) * (y - 0.5)); });
    const auto mean = meanCurvature(mesh);
    const auto gauss = gaussCurvature(mesh);
    REQUIRE(mean.size() == mesh.points.size());
    REQUIRE(gauss.size() == mesh.points.size());
    CHECK(allFinite(mean));
    CHECK(allFinite(gauss));
    for (std::size_t v = 0; v < gauss.size(); ++v) {
      if (isBoundary(v)) {
        CHECK(gauss[v] == 0);
      } else {
        CHECK(gauss[v] > 0);
        CHECK(mean[v] > 0);
      }
    }
    // At the apex z = -(x^2 + y^2) / 2 has H = 1 and K = 1.
    const std::size_t apex = static_cast<std::size_t>((n / 2) * n + n / 2);
    CHECK(mean[apex] == doctest::Approx(1).epsilon(0.02));
    CHECK(gauss[apex] == doctest::Approx(1).epsilon(0.02));
  }
}

TEST_CASE("curvature of degenerate input is zero, not NaN") {
  // An isolated vertex (3), a zero-area triangle, a triangle with a repeated
  // vertex, and an edge (0-1) shared by four triangles.
  const TriMesh mesh{{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {9, 9, 9}, {2, 0, 0}, {0, 0, 1}, {0, -1, 0}},
                     {{0, 1, 2}, {0, 1, 4}, {4, 4, 1}, {1, 0, 5}, {0, 1, 6}}};
  const auto mean = meanCurvature(mesh);
  const auto gauss = gaussCurvature(mesh);
  CHECK(allFinite(mean));
  CHECK(allFinite(gauss));
  CHECK(mean[3] == 0);
  CHECK(gauss[3] == 0);

  CHECK(meanCurvature(TriMesh()).empty());
  CHECK(gaussCurvature(TriMesh()).empty());
}

TEST_CASE("symmetricRange") {
  const auto check = [](std::vector<double> values, double cutoff, double expected) {
    const Range range = symmetricRange(values, cutoff);
    CHECK(range.min == -expected);
    CHECK(range.max == expected);
  };
  // Sorted: -5 -2 -1 0 1 2 3 4 7 10.
  const std::vector<double> values{-5, -1, 0, 2, 3, 10, -2, 1, 4, 7};
  check(values, 0.0, 10);   // k = 0: full range
  check(values, 0.1, 10);   // k = 1: sorted[0] and sorted[9], still the extremes
  check(values, 0.2, 7);    // k = 2: sorted[1] = -2, sorted[8] = 7
  check(values, 0.35, 4);   // k = 3: sorted[2] = -1, sorted[7] = 4
  check(values, 0.5, 2);    // k = 5: sorted[4] = 1 -> 0, sorted[5] = 2

  check({1, 2, 3}, 0.0, 3);     // one-sided data still gives a symmetric range
  check({-4, -2, -1}, 0.0, 4);
  check({3, 3, 3, 3}, 0.25, 3);
  check({-9, 1, 1, 1, 1, 1, 1, 1, 1, 6}, 0.2, 1);  // outliers on both sides are cut

  SUBCASE("fewer than three values give an empty range") {
    check({}, 0.1, 0);
    check({5}, 0.1, 0);
    check({-5, 5}, 0.1, 0);
  }
  SUBCASE("non-finite values are ignored") {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    check({nan, 1, inf, -2, 0.5, -inf}, 0.0, 2);
    check({nan, inf, 1, 2}, 0.0, 0);  // only two finite values
  }
  SUBCASE("same result as the full sort it replaces") {
    std::vector<double> data(1000);
    for (std::size_t i = 0; i < data.size(); ++i) data[i] = std::sin(static_cast<double>(i * i)) * static_cast<double>(i % 17);
    std::vector<double> sorted = data;
    std::sort(sorted.begin(), sorted.end());
    for (const double cutoff : {0.0, 0.01, 0.05, 0.3}) {
      const auto k = static_cast<std::size_t>(1000 * cutoff);
      const double expected = std::max(-std::min(sorted[k ? k - 1 : 0], 0.0), std::max(sorted[k ? 1000 - k : 999], 0.0));
      check(data, cutoff, expected);
    }
  }
}

TEST_CASE("floorRange") {
  // Sorted: 1 1.5 2 3 4 5 6 7 8 20.
  const std::vector<double> values{4, 1, 20, 2, 8, 1.5, 3, 7, 5, 6};
  const auto check = [&](double cutoff, double expected) {
    const Range range = floorRange(values, 1.0, cutoff);
    CHECK(range.min == 1.0);
    CHECK(range.max == expected);
  };
  check(0.0, 20);  // k = 0: the largest
  check(0.1, 20);  // k = 1: sorted[9]
  check(0.2, 8);   // k = 2: sorted[8]
  check(0.5, 5);   // k = 5: sorted[5]
  check(1.0, 1);   // k = 10: sorted[0]
  // Never below the floor; values that are not numbers do not count.
  const double nan = std::numeric_limits<double>::quiet_NaN(), inf = std::numeric_limits<double>::infinity();
  CHECK(floorRange(std::vector<double>{0.2, 0.5}, 1.0, 0.0).max == 1.0);
  const Range some = floorRange(std::vector<double>{nan, 3.0, inf, 2.0, nan}, 0.0, 0.0);
  CHECK(some.min == 0.0);
  CHECK(some.max == 3.0);
  const Range none = floorRange(std::vector<double>{nan, inf}, 2.5, 0.05);
  CHECK(none.min == 2.5);
  CHECK(none.max == 2.5);
  CHECK(floorRange({}, 0.0, 0.05).max == 0.0);
}
