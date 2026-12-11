#include "af/geom/pick.hh"

#include <algorithm>
#include <cmath>
#include <limits>

namespace af {
namespace {

// Weights that are barycentric up to rounding, made exactly so.
Vec3 normalized(Vec3 weights) {
  weights = weights.cwiseMax(0.0);
  return weights / weights.sum();
}

}  // namespace

std::optional<MeshPoint> intersect(const Vec3& origin, const Vec3& direction, std::span<const Vec3> points,
                                   std::span<const std::array<Index, 3>> triangles) {
  for (const auto& triangle : triangles)
    for (Index v : triangle)
      if (v >= points.size()) throw Error("intersect: a triangle refers to a vertex that does not exist");
  if (!origin.allFinite() || !direction.allFinite() || direction.squaredNorm() == 0.0) return std::nullopt;

  // Moeller and Trumbore: solve origin + t d = a + u e1 + v e2 by Cramer's rule.
  std::optional<MeshPoint> nearest;
  double nearestT = std::numeric_limits<double>::infinity();
  for (std::size_t i = 0; i < triangles.size(); ++i) {
    const Vec3 &a = points[triangles[i][0]], &b = points[triangles[i][1]], &c = points[triangles[i][2]];
    const Vec3 e1 = b - a, e2 = c - a;
    const Vec3 p = direction.cross(e2);
    const double det = e1.dot(p);
    // Relative to the sizes involved, so that the test does not depend on
    // the scale of the model.  (Also false for NaN.)
    if (!(std::abs(det) > 1e-12 * e1.norm() * e2.norm() * direction.norm())) continue;
    const Vec3 s = origin - a;
    const double u = s.dot(p) / det;
    const Vec3 q = s.cross(e1);
    const double v = direction.dot(q) / det;
    const double t = e2.dot(q) / det;
    // A hair of slack, so that a ray through an edge shared by two triangles
    // cannot slip between them.
    const double slack = 1e-12;
    if (!(u >= -slack && v >= -slack && u + v <= 1.0 + slack && t >= 0.0 && t < nearestT)) continue;
    nearestT = t;
    nearest = MeshPoint{i, normalized({1.0 - u - v, u, v})};
  }
  return nearest;
}

std::optional<MeshPoint> locate(const Vec2& position, std::span<const Vec2> points,
                                std::span<const std::array<Index, 3>> triangles, double tolerance) {
  for (const auto& triangle : triangles)
    for (Index v : triangle)
      if (v >= points.size()) throw Error("locate: a triangle refers to a vertex that does not exist");
  if (!position.allFinite()) return std::nullopt;

  const auto cross = [](const Vec2& a, const Vec2& b) { return a.x() * b.y() - a.y() * b.x(); };
  std::optional<MeshPoint> best;
  double bestLowest = -std::max(tolerance, 0.0);  // the lowest weight a triangle must reach to be taken
  for (std::size_t i = 0; i < triangles.size(); ++i) {
    const Vec2 &a = points[triangles[i][0]], &b = points[triangles[i][1]], &c = points[triangles[i][2]];
    const double area = cross(b - a, c - a);
    if (!(std::abs(area) > 0.0) || !std::isfinite(area)) continue;
    const Vec3 w{cross(b - position, c - position) / area, cross(c - position, a - position) / area,
                 cross(a - position, b - position) / area};
    const double lowest = w.minCoeff();
    if (!(lowest >= bestLowest)) continue;  // (also skips NaN)
    if (lowest >= 0.0) return MeshPoint{i, normalized(w)};  // inside: no better one to look for
    if (best && lowest == bestLowest) continue;             // keep the first of equals
    bestLowest = lowest;
    best = MeshPoint{i, normalized(w)};
  }
  return best;
}

}  // namespace af
