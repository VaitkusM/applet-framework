// Indexed triangle mesh and the per-vertex / per-edge quantities needed to draw it.
#pragma once

#include "af/geom/types.hh"

#include <array>
#include <vector>

namespace af {

/// Indexed triangle mesh.
///
/// All functions taking a TriMesh require every index to be < points.size()
/// (the readers in mesh_io.hh guarantee it). Meshes need not be closed,
/// manifold or free of degenerate triangles.
struct TriMesh {
  std::vector<Vec3> points;
  std::vector<std::array<Index, 3>> triangles;  ///< counter-clockwise seen from outside

  /// Bounding box of all points (referenced by a triangle or not). O(points).
  Box3 bounds() const;
};

/// Unit normal per vertex: the average of the incident triangle normals with
/// the weights of Nelson Max ("Weights for computing vertex normals from facet
/// normals", 1999), which are exact for vertices on a sphere. Vertices without
/// a non-degenerate incident triangle get the zero vector. O(triangles).
std::vector<Vec3> vertexNormals(const TriMesh& mesh);

/// Every undirected edge of the mesh exactly once as {lo, hi} with lo < hi,
/// sorted lexicographically (wireframe index list). O(triangles) expected.
std::vector<std::array<Index, 2>> uniqueEdges(const TriMesh& mesh);

}  // namespace af
