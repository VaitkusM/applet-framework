// Discrete curvature estimates on triangle meshes, and the robust value range
// used to map them to colours.
//
// Both estimators are O(triangles) expected time with a handful of flat
// allocations per call, so they can be re-run on every edit of an interactive
// model (5 to 10 ms for 200k triangles, in the browser as well).
#pragma once

#include "af/geom/mesh.hh"

#include <span>
#include <vector>

namespace af {

/// Mean curvature per vertex (unit: 1 / length):
///
///   H(v) = sum over edges e at v of dihedral(e) * |e|  /  (4 * A(v)),
///
/// where A(v) is a third of the area of the triangles at v, and dihedral(e) is
/// the angle between the normals of the two triangles sharing e, positive
/// where the surface is convex seen from outside. A sphere of radius r with
/// outward-facing (counter-clockwise) triangles gives about +1/r.
///
/// Edges that do not have exactly two non-degenerate triangles contribute
/// nothing; vertices with A(v) = 0 get 0. The result is always finite.
///
/// Accuracy: converges on regular meshes (six triangles per vertex, as in a
/// tessellated surface). The simple area A(v) biases the estimate where the
/// valence differs, e.g. by +15 % at the twelve 5-valent vertices of an
/// icosphere; the same holds for gaussCurvature().
std::vector<double> meanCurvature(const TriMesh& mesh);

/// Gaussian curvature per vertex (unit: 1 / length^2) by the angle deficit:
///
///   K(v) = (2 pi - sum of the triangle angles at v) / A(v),
///
/// with A(v) as in meanCurvature(). A sphere of radius r gives about 1/r^2.
/// The deficit is meaningless on the border of an open mesh, so vertices on a
/// boundary edge get 0, as do vertices with A(v) = 0. Always finite.
std::vector<double> gaussCurvature(const TriMesh& mesh);

/// Range {-m, m}, symmetric about 0, that covers `values` except for outliers:
/// the fraction `cutoffRatio` (in [0, 1], typically a few percent) of the
/// smallest and of the largest values is cut off. With n values, k =
/// floor(n * cutoffRatio) and `sorted` the values in ascending order,
///
///   m = max(-min(sorted[k ? k-1 : 0], 0), max(sorted[k ? n-k : n-1], 0)).
///
/// Non-finite values are ignored; fewer than 3 (finite) values give {0, 0}.
/// O(n) time, one allocation.
Range symmetricRange(std::span<const double> values, double cutoffRatio);

/// The range of a field that has a least value `floor` (a distortion that is
/// 0, or 1, where there is none): from `floor` to the value below which all
/// but the fraction `cutoffRatio` (in [0, 1]) of the values lie -- with n
/// finite values in ascending order and k = floor(n * cutoffRatio),
/// sorted[k ? n-k : n-1] --, and never less than `floor`. Non-finite values
/// are ignored; without a finite value {floor, floor}. O(n) time, one
/// allocation.
Range floorRange(std::span<const double> values, double floor, double cutoffRatio);

}  // namespace af
