#include "af/geom/curvature.hh"

#include "edges.hh"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <numbers>

namespace af {

std::vector<double> meanCurvature(const TriMesh& mesh) {
  const auto& points = mesh.points;

  // Unit triangle normals (zero for degenerate triangles) and vertex areas.
  std::vector<Vec3> normals(mesh.triangles.size());
  std::vector<double> area(points.size(), 0.0);
  for (std::size_t i = 0; i < mesh.triangles.size(); ++i) {
    const auto& t = mesh.triangles[i];
    const Vec3 n = (points[t[1]] - points[t[0]]).cross(points[t[2]] - points[t[0]]);
    const double doubleArea = n.norm();
    normals[i] = doubleArea > 0 ? Vec3(n / doubleArea) : Vec3(Vec3::Zero());
    for (const Index v : t) area[v] += doubleArea / 6;
  }

  // Sum of dihedral angle times length over the edges at each vertex.
  std::vector<double> curvature(points.size(), 0.0);
  detail::forEachEdge(mesh, [&](std::span<const detail::HalfEdge> sides) {
    if (sides.size() != 2) return;  // boundary or non-manifold
    const Vec3& n0 = normals[sides[0].triangle];
    const Vec3& n1 = normals[sides[1].triangle];
    const Vec3 edge = points[sides[0].to] - points[sides[0].from];
    const Vec3 turn = n0.cross(n1);
    // atan2 rather than acos(n0.n1): it keeps full precision for the small
    // angles of fine meshes, and yields 0 if a triangle is degenerate.
    const double angle = std::atan2(turn.norm(), n0.dot(n1));
    const double term = (turn.dot(edge) >= 0 ? angle : -angle) * edge.norm();
    curvature[sides[0].from] += term;
    curvature[sides[0].to] += term;
  });

  for (std::size_t v = 0; v < points.size(); ++v) {
    curvature[v] = area[v] > 0 ? curvature[v] / (4 * area[v]) : 0.0;
  }
  return curvature;
}

std::vector<double> gaussCurvature(const TriMesh& mesh) {
  const auto& points = mesh.points;

  std::vector<double> area(points.size(), 0.0);
  std::vector<double> curvature(points.size(), 2 * std::numbers::pi);  // becomes the angle deficit
  for (const auto& t : mesh.triangles) {
    const double doubleArea =
        (points[t[1]] - points[t[0]]).cross(points[t[2]] - points[t[0]]).norm();
    for (int c = 0; c < 3; ++c) {
      const Vec3& p = points[t[c]];
      const Vec3 a = points[t[(c + 1) % 3]] - p;
      const Vec3 b = points[t[(c + 2) % 3]] - p;
      curvature[t[c]] -= std::atan2(doubleArea, a.dot(b));  // |a x b| is the same at all corners
      area[t[c]] += doubleArea / 6;
    }
  }

  // Zero the area of boundary vertices, so that they get 0 below.
  detail::forEachEdge(mesh, [&](std::span<const detail::HalfEdge> sides) {
    if (sides.size() == 1) area[sides[0].from] = area[sides[0].to] = 0;
  });

  for (std::size_t v = 0; v < points.size(); ++v) {
    curvature[v] = area[v] > 0 ? curvature[v] / area[v] : 0.0;
  }
  return curvature;
}

Range symmetricRange(std::span<const double> values, double cutoffRatio) {
  std::vector<double> finite;
  finite.reserve(values.size());
  std::copy_if(values.begin(), values.end(), std::back_inserter(finite),
               [](double x) { return std::isfinite(x); });
  const std::size_t n = finite.size();
  if (n < 3) return {};

  // Only two order statistics are needed, so select instead of sorting.
  const auto sorted = [&](std::size_t i) {
    const auto nth = finite.begin() + static_cast<std::ptrdiff_t>(i);
    std::nth_element(finite.begin(), nth, finite.end());
    return *nth;
  };
  const auto k = static_cast<std::size_t>(static_cast<double>(n) * std::clamp(cutoffRatio, 0.0, 1.0));
  const double negative = std::min(sorted(k ? k - 1 : 0), 0.0);
  const double positive = std::max(sorted(k ? n - k : n - 1), 0.0);
  const double m = std::max(-negative, positive);
  return {-m, m};
}

Range floorRange(std::span<const double> values, double floor, double cutoffRatio) {
  std::vector<double> finite;
  finite.reserve(values.size());
  std::copy_if(values.begin(), values.end(), std::back_inserter(finite),
               [](double x) { return std::isfinite(x); });
  const std::size_t n = finite.size();
  if (n == 0) return {floor, floor};
  const auto k = static_cast<std::size_t>(static_cast<double>(n) * std::clamp(cutoffRatio, 0.0, 1.0));
  const auto nth = finite.begin() + static_cast<std::ptrdiff_t>(k ? n - k : n - 1);
  std::nth_element(finite.begin(), nth, finite.end());
  return {floor, std::max(*nth, floor)};
}

}  // namespace af
