#include "af/geom/isolines.hh"

#include <doctest.h>

#include <cmath>
#include <limits>
#include <vector>

using namespace af;

namespace {

// An n x n grid of squares over [0, 1]^2, two triangles each.
TriMesh grid(int n) {
  TriMesh mesh;
  for (int i = 0; i <= n; ++i)
    for (int j = 0; j <= n; ++j) mesh.points.emplace_back(double(i) / n, double(j) / n, 0.0);
  const auto at = [n](int i, int j) { return Index(i * (n + 1) + j); };
  for (int i = 0; i < n; ++i)
    for (int j = 0; j < n; ++j) {
      mesh.triangles.push_back({at(i, j), at(i + 1, j), at(i, j + 1)});
      mesh.triangles.push_back({at(i + 1, j), at(i + 1, j + 1), at(i, j + 1)});
    }
  return mesh;
}

std::vector<double> valuesOf(const TriMesh& mesh, double (*f)(const Vec3&)) {
  std::vector<double> values;
  for (const Vec3& p : mesh.points) values.push_back(f(p));
  return values;
}

double totalLength(const std::vector<Vec3>& ends) {
  double length = 0;
  for (std::size_t i = 0; i + 1 < ends.size(); i += 2) length += (ends[i + 1] - ends[i]).norm();
  return length;
}

}  // namespace

TEST_CASE("iso-lines of a linear field are straight lines") {
  const TriMesh mesh = grid(8);
  const std::vector<double> x = valuesOf(mesh, [](const Vec3& p) { return p.x(); });
  for (double level : {0.3, 0.5, 0.71}) {  // 0.5 passes exactly through vertices
    const std::vector<double> levels{level};
    const auto ends = positions(isolines(mesh.triangles, x, levels), mesh.points);
    REQUIRE(ends.size() % 2 == 0);
    REQUIRE(!ends.empty());
    for (const Vec3& p : ends) CHECK(p.x() == doctest::Approx(level));
    // One line across the unit square, covered exactly once.
    CHECK(totalLength(ends) == doctest::Approx(1.0));
  }
}

TEST_CASE("levels at and beyond the extremes of the field") {
  const TriMesh mesh = grid(4);
  const std::vector<double> x = valuesOf(mesh, [](const Vec3& p) { return p.x(); });
  const auto lengthAt = [&](double level) {
    const std::vector<double> levels{level};
    return totalLength(positions(isolines(mesh.triangles, x, levels), mesh.points));
  };
  // Outside the range of the field, and at its minimum (every vertex counts
  // as above): no line.
  CHECK(lengthAt(-1.0) == 0.0);
  CHECK(lengthAt(2.0) == 0.0);
  CHECK(lengthAt(0.0) == 0.0);
  // At the maximum the line runs through the vertices that attain it: here
  // along the border x = 1, once.
  CHECK(lengthAt(1.0) == doctest::Approx(1.0));
}

TEST_CASE("iso-lines of a radial field are circles") {
  const TriMesh mesh = grid(64);
  const std::vector<double> r = valuesOf(mesh, [](const Vec3& p) { return std::hypot(p.x() - 0.5, p.y() - 0.5); });
  const std::vector<double> levels{0.2, 0.4};
  const auto points = isolines(mesh.triangles, r, levels);
  const auto ends = positions(points, mesh.points);
  // Circumferences of the two circles, slightly shortened by the polygonal approximation.
  const double expected = 2 * 3.14159265358979 * (0.2 + 0.4);
  CHECK(totalLength(ends) == doctest::Approx(expected).epsilon(0.01));
  for (const EdgePoint& p : points) {
    CHECK(p.t >= 0.0);
    CHECK(p.t <= 1.0);
  }
}

TEST_CASE("the same lines can be placed on another embedding") {
  const TriMesh mesh = grid(8);
  const std::vector<double> x = valuesOf(mesh, [](const Vec3& p) { return p.x(); });
  const std::vector<double> levels{0.3};
  const auto points = isolines(mesh.triangles, x, levels);
  // Lift the grid by its own field: the line is lifted to z = level.
  std::vector<Vec3> lifted = mesh.points;
  for (Vec3& p : lifted) p.z() = 2.0 * p.x();
  for (const Vec3& p : positions(points, lifted)) CHECK(p.z() == doctest::Approx(0.6));
}

TEST_CASE("non-finite values and bad input") {
  const TriMesh mesh = grid(2);
  std::vector<double> x = valuesOf(mesh, [](const Vec3& p) { return p.x(); });
  const std::vector<double> levels{0.25, std::numeric_limits<double>::quiet_NaN()};
  const std::size_t all = isolines(mesh.triangles, x, levels).size();
  x[4] = std::numeric_limits<double>::quiet_NaN();  // the centre vertex: its six triangles drop out
  const auto fewer = isolines(mesh.triangles, x, levels);
  CHECK(fewer.size() < all);
  for (const EdgePoint& p : fewer) CHECK(std::isfinite(p.t));

  x.pop_back();  // one value short
  CHECK_THROWS_AS(isolines(mesh.triangles, x, levels), Error);
  const std::vector<EdgePoint> beyond{{0, 99, 0.5}};
  CHECK_THROWS_AS(positions(beyond, mesh.points), Error);
}

TEST_CASE("even levels lie strictly inside the range") {
  CHECK(evenLevels({0.0, 1.0}, 3) == std::vector<double>{0.25, 0.5, 0.75});
  CHECK(evenLevels({2.0, 4.0}, 1) == std::vector<double>{3.0});
  CHECK(evenLevels({0.0, 1.0}, 0).empty());
  CHECK(evenLevels({1.0, 1.0}, 5).empty());
  CHECK(evenLevels({0.0, std::numeric_limits<double>::infinity()}, 5).empty());
}
