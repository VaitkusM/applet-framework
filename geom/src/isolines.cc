#include "af/geom/isolines.hh"

#include <cmath>

namespace af {

std::vector<EdgePoint> isolines(std::span<const std::array<Index, 3>> triangles,
                                std::span<const double> values, std::span<const double> levels) {
  for (const auto& triangle : triangles)
    for (Index v : triangle)
      if (v >= values.size()) throw Error("isolines: a triangle refers to a vertex without a value");

  std::vector<EdgePoint> result;
  for (double level : levels) {
    if (!std::isfinite(level)) continue;
    for (const auto& triangle : triangles) {
      const double f[3] = {values[triangle[0]], values[triangle[1]], values[triangle[2]]};
      if (!std::isfinite(f[0]) || !std::isfinite(f[1]) || !std::isfinite(f[2])) continue;
      // A corner is "above" if its value is at least the level.  The line
      // crosses the edges whose ends differ: none, or exactly two of them.
      const bool above[3] = {f[0] >= level, f[1] >= level, f[2] >= level};
      if (above[0] == above[1] && above[1] == above[2]) continue;
      for (int i = 0; i < 3; ++i) {
        const int j = (i + 1) % 3;
        if (above[i] == above[j]) continue;
        // Always from the lower to the upper end, so that both triangles of
        // an edge compute the very same point.
        const int lo = above[i] ? j : i, hi = above[i] ? i : j;
        result.push_back({triangle[lo], triangle[hi], (level - f[lo]) / (f[hi] - f[lo])});
      }
    }
  }
  return result;
}

std::vector<Vec3> positions(std::span<const EdgePoint> edgePoints, std::span<const Vec3> points) {
  std::vector<Vec3> result;
  result.reserve(edgePoints.size());
  for (const EdgePoint& p : edgePoints) {
    if (p.a >= points.size() || p.b >= points.size()) throw Error("positions: an edge point lies beyond the mesh");
    result.push_back((1.0 - p.t) * points[p.a] + p.t * points[p.b]);
  }
  return result;
}

std::vector<double> evenLevels(Range range, int count) {
  std::vector<double> levels;
  if (count <= 0 || !std::isfinite(range.min) || !std::isfinite(range.max) || !(range.max > range.min)) return levels;
  levels.reserve(std::size_t(count));
  for (int k = 1; k <= count; ++k) levels.push_back(range.min + (range.max - range.min) * k / (count + 1));
  return levels;
}

}  // namespace af
