// Analytic test shapes with outward-facing (counter-clockwise) triangles.
#pragma once

#include "af/geom/mesh.hh"

#include <cmath>
#include <map>
#include <numbers>
#include <utility>

namespace af::test {

/// Regular tetrahedron inscribed in the cube [-1, 1]^3.
inline TriMesh tetrahedron() {
  return {{{1, 1, 1}, {1, -1, -1}, {-1, 1, -1}, {-1, -1, 1}},
          {{0, 1, 2}, {0, 3, 1}, {0, 2, 3}, {1, 3, 2}}};
}

/// Unit cube [0, 1]^3, two triangles per face.
inline TriMesh cube() {
  return {{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}, {0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}},
          {{0, 2, 1}, {0, 3, 2}, {4, 5, 6}, {4, 6, 7}, {0, 1, 5}, {0, 5, 4},
           {1, 2, 6}, {1, 6, 5}, {2, 3, 7}, {2, 7, 6}, {3, 0, 4}, {3, 4, 7}}};
}

/// Sphere of the given radius about the origin: an icosahedron whose
/// triangles are split in four `subdivisions` times.
inline TriMesh icosphere(int subdivisions, double radius) {
  const double g = std::numbers::phi;
  TriMesh mesh{{{-1, g, 0}, {1, g, 0}, {-1, -g, 0}, {1, -g, 0}, {0, -1, g}, {0, 1, g},
                {0, -1, -g}, {0, 1, -g}, {g, 0, -1}, {g, 0, 1}, {-g, 0, -1}, {-g, 0, 1}},
               {{0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11}, {1, 5, 9}, {5, 11, 4},
                {11, 10, 2}, {10, 7, 6}, {7, 1, 8}, {3, 9, 4}, {3, 4, 2}, {3, 2, 6}, {3, 6, 8},
                {3, 8, 9}, {4, 9, 5}, {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1}}};
  for (int s = 0; s < subdivisions; ++s) {
    std::map<std::pair<Index, Index>, Index> midpoints;
    const auto midpoint = [&](Index a, Index b) {
      const auto [it, isNew] = midpoints.try_emplace(std::minmax(a, b), static_cast<Index>(mesh.points.size()));
      if (isNew) mesh.points.push_back(0.5 * (mesh.points[a] + mesh.points[b]));
      return it->second;
    };
    std::vector<std::array<Index, 3>> triangles;
    for (const auto& t : mesh.triangles) {
      const Index ab = midpoint(t[0], t[1]), bc = midpoint(t[1], t[2]), ca = midpoint(t[2], t[0]);
      triangles.insert(triangles.end(), {{t[0], ab, ca}, {t[1], bc, ab}, {t[2], ca, bc}, {ab, bc, ca}});
    }
    mesh.triangles = std::move(triangles);
  }
  for (Vec3& p : mesh.points) p = radius * p.normalized();
  return mesh;
}

/// Torus about the z axis with an nu x nv grid of vertices; vertex (i, j) is
/// stored at i * nv + j and lies at angle 2 pi i / nu around the axis and
/// 2 pi j / nv around the tube (0 = outer equator, pi = inner equator).
inline TriMesh torus(double majorRadius, double minorRadius, int nu, int nv) {
  TriMesh mesh;
  for (int i = 0; i < nu; ++i) {
    for (int j = 0; j < nv; ++j) {
      const double u = 2 * std::numbers::pi * i / nu, v = 2 * std::numbers::pi * j / nv;
      const double ring = majorRadius + minorRadius * std::cos(v);
      mesh.points.emplace_back(ring * std::cos(u), ring * std::sin(u), minorRadius * std::sin(v));
    }
  }
  const auto vertex = [&](int i, int j) { return static_cast<Index>((i % nu) * nv + j % nv); };
  for (int i = 0; i < nu; ++i) {
    for (int j = 0; j < nv; ++j) {
      mesh.triangles.push_back({vertex(i, j), vertex(i + 1, j), vertex(i + 1, j + 1)});
      mesh.triangles.push_back({vertex(i, j), vertex(i + 1, j + 1), vertex(i, j + 1)});
    }
  }
  return mesh;
}

/// Open n x n vertex grid over [0, 1]^2 with height z = f(x, y); vertex
/// (i, j) is stored at i * n + j, normals point towards +z.
template <class Height>
TriMesh heightField(int n, Height&& f) {
  TriMesh mesh;
  for (int i = 0; i < n; ++i) {
    for (int j = 0; j < n; ++j) {
      const double x = static_cast<double>(i) / (n - 1), y = static_cast<double>(j) / (n - 1);
      mesh.points.emplace_back(x, y, f(x, y));
    }
  }
  const auto vertex = [n](int i, int j) { return static_cast<Index>(i * n + j); };
  for (int i = 0; i + 1 < n; ++i) {
    for (int j = 0; j + 1 < n; ++j) {
      mesh.triangles.push_back({vertex(i, j), vertex(i + 1, j), vertex(i + 1, j + 1)});
      mesh.triangles.push_back({vertex(i, j), vertex(i + 1, j + 1), vertex(i, j + 1)});
    }
  }
  return mesh;
}

}  // namespace af::test
