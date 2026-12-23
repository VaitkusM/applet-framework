#include "af/geom/mesh.hh"

#include "edges.hh"

#include <algorithm>

namespace af {

Box3 TriMesh::bounds() const {
  Box3 box;
  for (const Vec3& p : points) box.extend(p);
  return box;
}

std::vector<Vec3> vertexNormals(const TriMesh& mesh) {
  std::vector<Vec3> normals(mesh.points.size(), Vec3::Zero());
  for (const auto& t : mesh.triangles) {
    for (int c = 0; c < 3; ++c) {
      const Index v = t[c];
      const Vec3 in = mesh.points[v] - mesh.points[t[(c + 2) % 3]];
      const Vec3 out = mesh.points[t[(c + 1) % 3]] - mesh.points[v];
      // Max's weight sin(angle) / (|in| |out|) applied to the unit normal is
      // the plain cross product over |in|^2 |out|^2; no trigonometry needed.
      const double w = in.squaredNorm() * out.squaredNorm();
      normals[v] += in.cross(out) / (w == 0 ? 1 : w);
    }
  }
  for (Vec3& n : normals) n.normalize();  // leaves a zero vector as it is
  return normals;
}

std::vector<std::array<Index, 2>> uniqueEdges(const TriMesh& mesh) {
  std::vector<std::array<Index, 2>> edges;
  // A closed surface has 1.5 edges per triangle; open ones a few more.
  edges.reserve(mesh.triangles.size() * 3 / 2 + mesh.points.size() / 8);
  detail::forEachEdge(mesh, [&](std::span<const detail::HalfEdge> sides) {
    // (A triangle with a repeated vertex has a "side" from that vertex to
    // itself, which is no edge.)
    if (sides.front().lo() != sides.front().hi()) edges.push_back({sides.front().lo(), sides.front().hi()});
  });
  return edges;
}

std::vector<char> borderVertices(const TriMesh& mesh) {
  std::vector<char> border(mesh.points.size(), 0);
  detail::forEachEdge(mesh, [&](std::span<const detail::HalfEdge> sides) {
    if (sides.size() != 1 || sides.front().lo() == sides.front().hi()) return;
    border[sides.front().lo()] = border[sides.front().hi()] = 1;
  });
  return border;
}

namespace {

// One pass after another of `mix`: for every vertex, its own value and the
// sum and number of its neighbours' values, over the edges given.
template <class T, class Zero, class After>
std::vector<T> smoothed(const TriMesh& mesh, std::span<const T> values, int passes, std::span<const char> apart,
                        Zero zero, After after) {
  std::vector<T> current(values.begin(), values.end());
  if (passes <= 0 || values.size() != mesh.points.size()) return current;
  const bool masked = apart.size() == values.size();
  std::vector<std::array<Index, 2>> edges = uniqueEdges(mesh);
  if (masked)
    std::erase_if(edges, [&](const std::array<Index, 2>& e) { return apart[e[0]] || apart[e[1]]; });
  std::vector<T> sum(values.size());
  std::vector<int> count(values.size(), 0);
  for (const auto& e : edges) {
    ++count[e[0]];
    ++count[e[1]];
  }
  for (int pass = 0; pass < passes; ++pass) {
    std::fill(sum.begin(), sum.end(), zero());
    for (const auto& e : edges) {
      sum[e[0]] += current[e[1]];
      sum[e[1]] += current[e[0]];
    }
    for (std::size_t v = 0; v < current.size(); ++v)
      if (count[v] > 0) current[v] = after(T(0.5 * current[v] + sum[v] * (0.5 / count[v])), current[v]);
  }
  return current;
}

}  // namespace

std::vector<double> laplaceSmoothed(const TriMesh& mesh, std::span<const double> values, int passes,
                                    std::span<const char> apart) {
  return smoothed<double>(mesh, values, passes, apart, [] { return 0.0; }, [](double next, double) { return next; });
}

std::vector<Vec3> laplaceSmoothedDirections(const TriMesh& mesh, std::span<const Vec3> directions, int passes) {
  return smoothed<Vec3>(mesh, directions, passes, {}, [] { return Vec3(Vec3::Zero()); }, [](const Vec3& next, const Vec3& before) {
    const double length = next.norm();
    return length > 0 ? Vec3(next / length) : before;
  });
}

}  // namespace af
