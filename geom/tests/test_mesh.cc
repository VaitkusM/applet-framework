#include "af/geom/mesh.hh"

#include "shapes.hh"

#include <doctest.h>

#include <cmath>

using namespace af;

TEST_CASE("Box3 starts empty and grows with its contents") {
  Box3 box;
  CHECK(box.empty());
  CHECK(box.diagonal() == 0);
  CHECK(box.size() == Vec3::Zero());
  CHECK(box.center() == Vec3::Zero());

  box.extend(Vec3(1, 2, 3));
  CHECK_FALSE(box.empty());
  CHECK(box.min == Vec3(1, 2, 3));
  CHECK(box.max == Vec3(1, 2, 3));
  CHECK(box.diagonal() == 0);

  box.extend(Vec3(-1, 4, 0));
  CHECK(box.min == Vec3(-1, 2, 0));
  CHECK(box.max == Vec3(1, 4, 3));
  CHECK(box.center() == Vec3(0, 3, 1.5));
  CHECK(box.size() == Vec3(2, 2, 3));
  CHECK(box.diagonal() == doctest::Approx(std::sqrt(17.0)));
}

TEST_CASE("Box3 union") {
  Box3 a, b;
  a.extend(Vec3(0, 0, 0));
  a.extend(Vec3(1, 1, 1));
  b.extend(Vec3(2, -1, 0.5));

  Box3 unchanged = a;
  unchanged.extend(Box3());
  CHECK(unchanged.min == a.min);
  CHECK(unchanged.max == a.max);

  Box3 fromEmpty;
  fromEmpty.extend(a);
  CHECK(fromEmpty.min == a.min);
  CHECK(fromEmpty.max == a.max);

  a.extend(b);
  CHECK(a.min == Vec3(0, -1, 0));
  CHECK(a.max == Vec3(2, 1, 1));
}

TEST_CASE("TriMesh::bounds") {
  CHECK(TriMesh().bounds().empty());
  const Box3 box = test::cube().bounds();
  CHECK(box.min == Vec3(0, 0, 0));
  CHECK(box.max == Vec3(1, 1, 1));
}

TEST_CASE("vertexNormals of a regular tetrahedron point away from the centre") {
  const TriMesh mesh = test::tetrahedron();
  const auto normals = vertexNormals(mesh);
  REQUIRE(normals.size() == 4);
  for (std::size_t v = 0; v < 4; ++v) {
    CHECK((normals[v] - mesh.points[v].normalized()).norm() < 1e-14);
  }
}

TEST_CASE("vertexNormals of a cube do not depend on how its faces are split") {
  const TriMesh mesh = test::cube();
  const auto normals = vertexNormals(mesh);
  for (std::size_t v = 0; v < 8; ++v) {
    const Vec3 diagonal = (mesh.points[v] - Vec3(0.5, 0.5, 0.5)).normalized();
    CHECK((normals[v] - diagonal).norm() < 1e-14);
  }
}

TEST_CASE("vertexNormals are exact for vertices on a sphere") {
  const TriMesh mesh = test::icosphere(2, 3.0);
  const auto normals = vertexNormals(mesh);
  for (std::size_t v = 0; v < mesh.points.size(); ++v) {
    CHECK((normals[v] - mesh.points[v] / 3.0).norm() < 1e-12);
  }
}

TEST_CASE("vertexNormals: isolated vertices and degenerate triangles give zero") {
  TriMesh mesh{{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {5, 5, 5}, {2, 0, 0}}, {{0, 1, 2}, {0, 1, 4}, {4, 4, 4}}};
  const auto normals = vertexNormals(mesh);
  CHECK(normals[0] == Vec3(0, 0, 1));
  CHECK(normals[2] == Vec3(0, 0, 1));
  CHECK(normals[3] == Vec3::Zero());
  CHECK(normals[4] == Vec3::Zero());
}

TEST_CASE("uniqueEdges lists each edge once, sorted") {
  using Edges = std::vector<std::array<Index, 2>>;
  CHECK(uniqueEdges(test::tetrahedron()) == Edges{{0, 1}, {0, 2}, {0, 3}, {1, 2}, {1, 3}, {2, 3}});
  CHECK(uniqueEdges(test::cube()).size() == 18);  // 12 cube edges + 6 face diagonals
  CHECK(uniqueEdges(TriMesh()).empty());
  // A triangle with a repeated vertex contributes its one real edge.
  TriMesh degenerate;
  degenerate.points = {Vec3(0, 0, 0), Vec3(1, 0, 0)};
  degenerate.triangles = {{0, 0, 1}};
  CHECK(uniqueEdges(degenerate) == Edges{{0, 1}});

  // An open strip of two triangles, with its diagonal given in both directions.
  const TriMesh strip{{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}}, {{2, 0, 1}, {0, 2, 3}}};
  CHECK(uniqueEdges(strip) == Edges{{0, 1}, {0, 2}, {0, 3}, {1, 2}, {2, 3}});

  // Euler's formula for a closed surface of genus 0: V - E + F = 2.
  const TriMesh sphere = test::icosphere(3, 1.0);
  CHECK(sphere.points.size() - uniqueEdges(sphere).size() + sphere.triangles.size() == 2);
}
