#include "af/geom/pick.hh"

#include <doctest.h>

#include <cmath>
#include <limits>
#include <vector>

using namespace af;

namespace {

using Triangles = std::vector<std::array<Index, 3>>;

// The unit square in the plane z = 0 as two triangles sharing the diagonal
// from (1, 0) to (0, 1), and a copy of it at z = 1.
const std::vector<Vec3> kPoints{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}, {0, 0, 1}, {1, 0, 1}, {0, 1, 1}, {1, 1, 1}};
const Triangles kLower{{0, 1, 2}, {1, 3, 2}};
const Triangles kBoth{{0, 1, 2}, {1, 3, 2}, {4, 5, 6}, {5, 7, 6}};

Vec3 pointOf(const MeshPoint& at, const Triangles& triangles) {
  return interpolate<Vec3>(at, triangles, kPoints);
}

}  // namespace

TEST_CASE("intersect: the hit point lies on the ray and in the triangle") {
  const Vec3 origin{0.2, 0.3, 5.0}, direction{0, 0, -2};  // not of unit length
  const auto hit = intersect(origin, direction, kPoints, kLower);
  REQUIRE(hit);
  CHECK(hit->triangle == 0);
  CHECK(hit->weights.sum() == doctest::Approx(1.0).epsilon(1e-15));
  CHECK(hit->weights.minCoeff() >= 0.0);
  CHECK((pointOf(*hit, kLower) - Vec3(0.2, 0.3, 0.0)).norm() < 1e-14);
  // The other triangle, and an oblique ray.
  const Vec3 target{0.9, 0.7, 0.0}, from{-3.0, 2.0, 4.0};
  const auto oblique = intersect(from, target - from, kPoints, kLower);
  REQUIRE(oblique);
  CHECK(oblique->triangle == 1);
  CHECK((pointOf(*oblique, kLower) - target).norm() < 1e-13);
}

TEST_CASE("intersect: the nearest triangle wins, from either side") {
  const auto fromAbove = intersect({0.2, 0.3, 5.0}, {0, 0, -1}, kPoints, kBoth);
  REQUIRE(fromAbove);
  CHECK(fromAbove->triangle == 2);
  const auto fromBelow = intersect({0.2, 0.3, -5.0}, {0, 0, 1}, kPoints, kBoth);
  REQUIRE(fromBelow);
  CHECK(fromBelow->triangle == 0);
  // Between the two sheets only the one ahead counts.
  const auto between = intersect({0.2, 0.3, 0.5}, {0, 0, 1}, kPoints, kBoth);
  REQUIRE(between);
  CHECK(between->triangle == 2);
}

TEST_CASE("intersect: misses") {
  CHECK_FALSE(intersect({2.0, 0.3, 5.0}, {0, 0, -1}, kPoints, kLower));  // beside the square
  CHECK_FALSE(intersect({0.2, 0.3, 5.0}, {0, 0, 1}, kPoints, kLower));   // behind the origin
  CHECK_FALSE(intersect({-1.0, 0.3, 0.0}, {1, 0, 0}, kPoints, kLower));  // in the plane, edge-on
  CHECK_FALSE(intersect({0.2, 0.3, 5.0}, {0, 0, 0}, kPoints, kLower));   // no direction
  const double nan = std::numeric_limits<double>::quiet_NaN();
  CHECK_FALSE(intersect({0.2, nan, 5.0}, {0, 0, -1}, kPoints, kLower));
  CHECK_FALSE(intersect({0.2, 0.3, 5.0}, {0, 0, -1}, kPoints, Triangles{}));
}

TEST_CASE("intersect: a ray through a shared edge or a vertex hits") {
  const auto onDiagonal = intersect({0.5, 0.5, 1.0}, {0, 0, -1}, kPoints, kLower);
  REQUIRE(onDiagonal);
  CHECK((pointOf(*onDiagonal, kLower) - Vec3(0.5, 0.5, 0.0)).norm() < 1e-14);
  const auto atVertex = intersect({1.0, 1.0, 1.0}, {0, 0, -1}, kPoints, kLower);
  REQUIRE(atVertex);
  CHECK(atVertex->triangle == 1);
  CHECK(atVertex->weights[1] == doctest::Approx(1.0));
}

TEST_CASE("intersect: degenerate and non-finite triangles are skipped, bad indices rejected") {
  std::vector<Vec3> points = kPoints;
  points.push_back({std::numeric_limits<double>::quiet_NaN(), 0, 2});
  const Triangles triangles{{0, 0, 1}, {4, 5, 8}, {0, 1, 2}};
  const auto hit = intersect({0.2, 0.3, 5.0}, {0, 0, -1}, points, triangles);
  REQUIRE(hit);
  CHECK(hit->triangle == 2);
  CHECK_THROWS_AS(intersect({0, 0, 1}, {0, 0, -1}, kPoints, Triangles{{0, 1, 99}}), Error);
}

TEST_CASE("locate: the containing triangle and its weights") {
  const std::vector<Vec2> points{{0, 0}, {1, 0}, {0, 1}, {1, 1}};
  const auto a = locate({0.2, 0.3}, points, kLower);
  REQUIRE(a);
  CHECK(a->triangle == 0);
  CHECK(a->weights[0] == doctest::Approx(0.5));
  CHECK(a->weights[1] == doctest::Approx(0.2));
  CHECK(a->weights[2] == doctest::Approx(0.3));
  const auto b = locate({0.9, 0.7}, points, kLower);
  REQUIRE(b);
  CHECK(b->triangle == 1);
  CHECK((interpolate<Vec2>(*b, kLower, points) - Vec2(0.9, 0.7)).norm() < 1e-15);
  // Clockwise triangles are found as well.
  const auto c = locate({0.2, 0.3}, points, Triangles{{0, 2, 1}});
  REQUIRE(c);
  CHECK((interpolate<Vec2>(*c, Triangles{{0, 2, 1}}, points) - Vec2(0.2, 0.3)).norm() < 1e-15);
}

TEST_CASE("locate: edges, vertices, outside") {
  const std::vector<Vec2> points{{0, 0}, {1, 0}, {0, 1}, {1, 1}};
  const auto vertex = locate({1, 1}, points, kLower);
  REQUIRE(vertex);
  CHECK(vertex->triangle == 1);
  CHECK(vertex->weights[1] == 1.0);
  CHECK(locate({0.5, 0.5}, points, kLower));  // on the shared edge
  CHECK_FALSE(locate({1.5, 0.5}, points, kLower));
  CHECK_FALSE(locate({std::numeric_limits<double>::quiet_NaN(), 0.5}, points, kLower));
  // Just outside: within the tolerance it is moved onto the triangle.
  const auto near = locate({0.5, -1e-12}, points, kLower);
  REQUIRE(near);
  CHECK(near->triangle == 0);
  CHECK(near->weights.minCoeff() >= 0.0);
  CHECK(near->weights.sum() == doctest::Approx(1.0).epsilon(1e-15));
  CHECK_FALSE(locate({0.5, -1e-6}, points, kLower));
  CHECK(locate({0.5, -1e-6}, points, kLower, 1e-3));
  // Triangles without area are skipped; bad indices rejected.
  CHECK_FALSE(locate({0.5, 0.0}, points, Triangles{{0, 1, 1}}));
  CHECK_THROWS_AS(locate({0.5, 0.5}, points, Triangles{{0, 1, 9}}), Error);
}

TEST_CASE("interpolate: exact at a vertex, linear inside, checked") {
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const std::vector<double> values{1.0, nan, 5.0, 7.0};
  // At vertex 0 of triangle 0 the NaN of vertex 1 is not read.
  CHECK(interpolate<double>({0, {1, 0, 0}}, kLower, values) == 1.0);
  CHECK(interpolate<double>({0, {0, 0, 1}}, kLower, std::vector<double>{nan, nan, 5.0, 7.0}) == 5.0);
  CHECK(interpolate<double>({1, {0, 0.25, 0.75}}, kLower, values) == doctest::Approx(0.25 * 7.0 + 0.75 * 5.0));
  CHECK_THROWS_AS(interpolate<double>({2, {1, 0, 0}}, kLower, values), Error);
  CHECK_THROWS_AS(interpolate<double>({0, {1, 0, 0}}, kLower, std::vector<double>{1.0}), Error);
}
