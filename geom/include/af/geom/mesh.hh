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

/// Laplace smoothing of a value per vertex: `passes` times, every vertex gets
/// the mean of its own value and a weighted mean of the values at the
/// vertices it shares a triangle with,
///
///   x(v) <- x(v) / 2 + (sum of w(v, u) x(u)) / (2 * sum of w(v, u)).
///
/// The weights are the mean value coordinates (M. Floater, "Mean value
/// coordinates", 2003): w(v, u) = (tan(a / 2) + tan(b / 2)) / |u - v|, with a
/// and b the angles at v of the two triangles on the edge v u. They are
/// positive, and in a flat piece of mesh the weighted mean of the neighbours
/// of a vertex is that vertex: a value that varies linearly over the mesh
/// stays as it is, however uneven the triangles. (With equal weights the mean
/// is taken at the centroid of the neighbours, which on an uneven mesh is
/// somewhere else: that adds the unevenness of the mesh to the values.) What
/// varies from vertex to vertex -- the noise of a discrete estimate -- is
/// damped most, at the price of flattening sharp features as well.
///
/// The vertices on the border of the mesh (borderVertices()) have their
/// neighbours on one side only and keep their values. `fixed`, if given (one
/// flag per vertex), names more vertices that do; `apart`, vertices that keep
/// their values and are not read by the others either -- for values that mean
/// nothing there, like the curvature estimates on the border.
///
/// `values` must have one entry per vertex (otherwise it is returned as it
/// is); passes <= 0 returns it unchanged. Degenerate triangles are passed
/// over. O(passes * triangles).
std::vector<double> laplaceSmoothed(const TriMesh& mesh, std::span<const double> values, int passes,
                                    std::span<const char> apart = {}, std::span<const char> fixed = {});

/// The same for unit vectors (normals): every pass is followed by bringing
/// the vectors back to unit length; one that the pass makes zero keeps its
/// value from before the pass.
std::vector<Vec3> laplaceSmoothedDirections(const TriMesh& mesh, std::span<const Vec3> directions, int passes);

}  // namespace af
