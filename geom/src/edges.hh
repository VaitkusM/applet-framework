// Internal: edge adjacency of a triangle mesh.
#pragma once

#include "af/geom/mesh.hh"

#include <algorithm>
#include <cstddef>
#include <span>
#include <vector>

namespace af::detail {

/// One side of a triangle, directed as it appears in the triangle.
struct HalfEdge {
  Index from, to;
  Index triangle;
  Index lo() const { return std::min(from, to); }
  Index hi() const { return std::max(from, to); }
};

/// Calls visit(std::span<const HalfEdge>) once per undirected edge of the
/// mesh, in lexicographic order of (lo, hi), with all half-edges on that edge:
/// one on a boundary, two (in opposite directions, if the triangles are
/// oriented consistently) in the interior of a manifold mesh.
///
/// O(triangles) for meshes of bounded vertex valence: a counting sort by the
/// lower vertex leaves buckets of a few half-edges, which are then sorted by
/// the upper vertex (O(n log n) in the worst case). Two allocations.
template <class Visit>
void forEachEdge(const TriMesh& mesh, Visit&& visit) {
  // start[v + 2] counts the half-edges with lower vertex v. After the prefix
  // sum start[v + 1] is where bucket v begins; filling advances it to where
  // the bucket ends, so finally bucket v is [start[v], start[v + 1]).
  std::vector<std::size_t> start(mesh.points.size() + 2, 0);
  for (const auto& t : mesh.triangles) {
    for (int c = 0; c < 3; ++c) ++start[std::min(t[c], t[(c + 1) % 3]) + 2];
  }
  for (std::size_t v = 2; v < start.size(); ++v) start[v] += start[v - 1];

  std::vector<HalfEdge> edges(3 * mesh.triangles.size());
  for (std::size_t i = 0; i < mesh.triangles.size(); ++i) {
    const auto& t = mesh.triangles[i];
    for (int c = 0; c < 3; ++c) {
      const HalfEdge e{t[c], t[(c + 1) % 3], static_cast<Index>(i)};
      edges[start[e.lo() + 1]++] = e;
    }
  }

  for (std::size_t v = 0; v < mesh.points.size(); ++v) {
    const auto first = edges.begin() + static_cast<std::ptrdiff_t>(start[v]);
    const auto last = edges.begin() + static_cast<std::ptrdiff_t>(start[v + 1]);
    std::sort(first, last, [](const HalfEdge& a, const HalfEdge& b) { return a.hi() < b.hi(); });
    for (auto run = first; run != last;) {
      const auto next = std::find_if(run, last, [&](const HalfEdge& e) { return e.hi() != run->hi(); });
      visit(std::span<const HalfEdge>(run, next));
      run = next;
    }
  }
}

}  // namespace af::detail
