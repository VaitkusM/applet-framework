// Iso-lines of a scalar field given at the vertices of a triangle mesh.
//
// The lines are found once, as points on mesh edges, and can then be placed
// on any embedding of the same triangles: the surface itself, a flat
// parameter domain, a height field over that domain.
#pragma once

#include "af/geom/mesh.hh"

#include <span>
#include <vector>

namespace af {

/// A point on the mesh edge from vertex `a` to vertex `b`:
/// (1 - t) * P[a] + t * P[b], with t in [0, 1].
struct EdgePoint {
  Index a = 0, b = 0;
  double t = 0;
};

/// The iso-lines of the piecewise linear field with value values[v] at vertex
/// v, at each of `levels`: line segments, two EdgePoints each, one segment for
/// every triangle a level passes through.  The segments of one level follow
/// each other in `levels` order (the caller can tell levels apart by counting
/// only if it asks for one level at a time).
///
/// A vertex whose value equals a level exactly counts as lying above it, so
/// a line through vertices is found from one side only.  A level equal to
/// the minimum of the field gives no line, one equal to its maximum the line
/// through the vertices attaining it — twice where that line is an edge with
/// a triangle on either side (a ridge).  Triangles with a non-finite value
/// at a corner are skipped, as are non-finite levels.  O(triangles * levels).
///
/// Throws af::Error if a triangle refers to a vertex without a value.
std::vector<EdgePoint> isolines(std::span<const std::array<Index, 3>> triangles,
                                std::span<const double> values, std::span<const double> levels);

/// The positions of edge points in the embedding `points` of the mesh.
/// Throws af::Error if an edge point refers to a vertex beyond `points`.
std::vector<Vec3> positions(std::span<const EdgePoint> edgePoints, std::span<const Vec3> points);

/// `count` levels evenly spaced strictly inside [range.min, range.max]:
/// min + (max - min) * k / (count + 1) for k = 1 .. count.  Empty if the
/// range is empty or not finite, or count <= 0.
std::vector<double> evenLevels(Range range, int count);

}  // namespace af
