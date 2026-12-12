#include "af/geom/mesh.hh"

#include "edges.hh"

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

}  // namespace af
