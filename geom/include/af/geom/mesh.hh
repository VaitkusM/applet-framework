// Indexed triangle mesh and the per-vertex / per-edge quantities needed to draw it.
#pragma once

#include "af/geom/types.hh"

#include <array>
#include <span>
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

/// Per vertex, whether it lies on the border of the mesh: on an edge that has
/// exactly one triangle. (1 or 0.) O(triangles) expected.
std::vector<char> borderVertices(const TriMesh& mesh);

/// Laplace smoothing of a value per vertex, with uniform weights: `passes`
/// times, every vertex gets the mean of its own value and the mean of the
/// values at the vertices it shares an edge with,
///
///   x(v) <- x(v) / 2 + (sum of x(w) over the neighbours w of v) / (2 n(v)).
///
/// A vertex without neighbours keeps its value. A constant stays what it is;
/// what varies from vertex to vertex (the noise of a discrete estimate) is
/// damped most, at the price of flattening sharp features as well.
///
/// `apart`, if given (one flag per vertex): the vertices flagged keep their
/// values and do not count as neighbours of the others -- for values that mean
/// nothing there, like gaussCurvature() on the border of a mesh.
///
/// `values` must have one entry per vertex (otherwise it is returned as it
/// is); passes <= 0 returns it unchanged. O(passes * triangles).
std::vector<double> laplaceSmoothed(const TriMesh& mesh, std::span<const double> values, int passes,
                                    std::span<const char> apart = {});

/// The same for unit vectors (normals): every pass is followed by bringing
/// the vectors back to unit length; one that the pass makes zero keeps its
/// value from before the pass.
std::vector<Vec3> laplaceSmoothedDirections(const TriMesh& mesh, std::span<const Vec3> directions, int passes);

}  // namespace af
