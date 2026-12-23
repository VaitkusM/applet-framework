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

// The passes of laplaceSmoothed for values of type T; `after(next, before)`
// finishes the new value of a vertex.
template <class T, class Zero, class After>
std::vector<T> smoothed(const TriMesh& mesh, std::span<const T> values, int passes, std::span<const char> apart,
                        std::span<const char> fixed, Zero zero, After after) {
  std::vector<T> current(values.begin(), values.end());
  const std::size_t n = mesh.points.size();
  if (passes <= 0 || values.size() != n) return current;
  // What a vertex does: 0 moves, 1 stays and is read, 2 stays and is not read.
  std::vector<char> role = borderVertices(mesh);
  if (fixed.size() == n)
    for (std::size_t v = 0; v < n; ++v) role[v] = role[v] || fixed[v];
  if (apart.size() == n)
    for (std::size_t v = 0; v < n; ++v)
      if (apart[v]) role[v] = 2;
  // Per corner of a triangle, with a the vertex of the corner and b, c the other two: the
  // weights of b and of c for a, tan(angle / 2) / |b - a| and tan(angle / 2) / |c - a|.
  struct Term {
    Index to, from;
    double weight;
  };
  std::vector<Term> terms;
  terms.reserve(6 * mesh.triangles.size());
  std::vector<double> total(n, 0.0);
  for (const auto& t : mesh.triangles) {
    for (int corner = 0; corner < 3; ++corner) {
      const Index a = t[corner], b = t[(corner + 1) % 3], c = t[(corner + 2) % 3];
      if (role[a] != 0) continue;
      const Vec3 u = mesh.points[b] - mesh.points[a], v = mesh.points[c] - mesh.points[a];
      const double lu = u.norm(), lv = v.norm(), sine = u.cross(v).norm(), denominator = lu * lv + u.dot(v);
      // (tan(angle / 2) = sin / (1 + cos); nothing from a triangle without area.)
      if (!(sine > 0) || !(denominator > 0)) continue;
      const double tangent = sine / denominator;
      if (role[b] != 2) {
        terms.push_back({a, b, tangent / lu});
        total[a] += tangent / lu;
      }
      if (role[c] != 2) {
        terms.push_back({a, c, tangent / lv});
        total[a] += tangent / lv;
      }
    }
  }
  std::vector<T> sum(n);
  for (int pass = 0; pass < passes; ++pass) {
    std::fill(sum.begin(), sum.end(), zero());
    for (const Term& term : terms) sum[term.to] += current[term.from] * term.weight;
    for (std::size_t v = 0; v < n; ++v)
      if (total[v] > 0) current[v] = after(T(0.5 * current[v] + sum[v] * (0.5 / total[v])), current[v]);
  }
  return current;
}

}  // namespace

std::vector<double> laplaceSmoothed(const TriMesh& mesh, std::span<const double> values, int passes,
                                    std::span<const char> apart, std::span<const char> fixed) {
  return smoothed<double>(mesh, values, passes, apart, fixed, [] { return 0.0; }, [](double next, double) { return next; });
}

std::vector<Vec3> laplaceSmoothedDirections(const TriMesh& mesh, std::span<const Vec3> directions, int passes) {
  return smoothed<Vec3>(mesh, directions, passes, {}, {}, [] { return Vec3(Vec3::Zero()); }, [](const Vec3& next, const Vec3& before) {
    const double length = next.norm();
    return length > 0 ? Vec3(next / length) : before;
  });
}

}  // namespace af
