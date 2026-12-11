// Points of a triangle mesh: where a ray meets it, and which triangle of a
// planar triangulation contains a position.
//
// Both answers are a MeshPoint — a triangle and barycentric weights — which
// names the same point in every embedding of the triangles (a surface, its
// flat parameter domain, a height field over that domain) and interpolates
// anything given per vertex.
#pragma once

#include "af/geom/mesh.hh"

#include <optional>
#include <span>

namespace af {

/// The point w[0] * P[a] + w[1] * P[b] + w[2] * P[c] of triangle {a, b, c};
/// the weights sum to 1.
struct MeshPoint {
  std::size_t triangle = 0;
  Vec3 weights{1, 0, 0};
};

/// Where the ray origin + t * direction, t >= 0, first meets the triangles,
/// seen from either side; nothing if it misses them all.  `direction` need
/// not have unit length (a zero or non-finite ray hits nothing).  Triangles
/// that are degenerate, edge-on to the ray or have a non-finite corner are
/// skipped.  The weights are clamped to [0, 1] and sum to 1.
/// O(triangles): meant for a click, not for every pixel.
///
/// Throws af::Error if a triangle refers to a vertex beyond `points`.
std::optional<MeshPoint> intersect(const Vec3& origin, const Vec3& direction, std::span<const Vec3> points,
                                   std::span<const std::array<Index, 3>> triangles);

/// The triangle of a triangulation in the plane that contains `position`.
/// A position on an edge or at a vertex belongs to the first triangle found
/// to hold it; one outside every triangle by no more than `tolerance` (in
/// barycentric weight, i.e. relative to the triangle's size) is moved onto
/// the nearest such triangle; further out there is nothing.  Triangles of
/// zero area are skipped.  The weights are clamped to [0, 1] and sum to 1.
/// O(triangles).
///
/// Throws af::Error if a triangle refers to a vertex beyond `points`.
std::optional<MeshPoint> locate(const Vec2& position, std::span<const Vec2> points,
                                std::span<const std::array<Index, 3>> triangles, double tolerance = 1e-9);

/// The value at a mesh point of something given per vertex (anything with
/// scalar multiplication and addition: numbers, points).  A corner with
/// weight zero is not read, so a mesh point at a vertex gives that vertex's
/// value exactly, whatever the other two hold.
///
/// Throws af::Error if the triangle or one of its vertices does not exist.
template <class T>
T interpolate(const MeshPoint& at, std::span<const std::array<Index, 3>> triangles, std::span<const T> values) {
  if (at.triangle >= triangles.size()) throw Error("interpolate: no such triangle");
  const std::array<Index, 3>& corners = triangles[at.triangle];
  for (Index v : corners)
    if (v >= values.size()) throw Error("interpolate: a triangle refers to a vertex without a value");
  std::optional<T> result;
  for (std::size_t i = 0; i < 3; ++i) {
    const double weight = at.weights[Eigen::Index(i)];
    if (weight == 0.0) continue;
    const T term = values[corners[i]] * weight;
    result = result ? T(*result + term) : term;
  }
  return result ? *result : T(values[corners[0]] * 0.0);  // (no weights at all)
}

}  // namespace af
