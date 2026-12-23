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

TEST_CASE("borderVertices: the vertices of edges with one triangle") {
  CHECK(borderVertices(test::tetrahedron()) == std::vector<char>{0, 0, 0, 0});
  CHECK(borderVertices(TriMesh()).empty());
  // A fan of four triangles about vertex 0: the rim is the border.
  const TriMesh fan{{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {-1, 0, 0}, {0, -1, 0}, {5, 5, 5}},
                    {{0, 1, 2}, {0, 2, 3}, {0, 3, 4}, {0, 4, 1}}};
  CHECK(borderVertices(fan) == std::vector<char>{0, 1, 1, 1, 1, 0});  // (the last vertex is in no triangle)
}

TEST_CASE("laplaceSmoothed: the mean of a value and the mean of its neighbours") {
  const TriMesh fan{{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {-1, 0, 0}, {0, -1, 0}, {5, 5, 5}},
                    {{0, 1, 2}, {0, 2, 3}, {0, 3, 4}, {0, 4, 1}}};
  const std::vector<double> values{8, 1, 2, 3, 4, 7};
  // Vertex 0 has the four others as neighbours; vertex 1 has 0, 2 and 4; ...; vertex 5 has none.
  const std::vector<double> once = laplaceSmoothed(fan, values, 1);
  REQUIRE(once.size() == 6);
  CHECK(once[0] == doctest::Approx(4 + 10.0 / 8));
  CHECK(once[1] == doctest::Approx(0.5 + 14.0 / 6));
  CHECK(once[2] == doctest::Approx(1 + 12.0 / 6));
  CHECK(once[3] == doctest::Approx(1.5 + 14.0 / 6));
  CHECK(once[4] == doctest::Approx(2 + 12.0 / 6));
  CHECK(once[5] == 7);
  // Two passes are one pass of one pass; none, and a wrong number of values, change nothing.
  CHECK(laplaceSmoothed(fan, values, 2) == laplaceSmoothed(fan, once, 1));
  CHECK(laplaceSmoothed(fan, values, 0) == values);
  CHECK(laplaceSmoothed(fan, values, -3) == values);
  CHECK(laplaceSmoothed(fan, std::vector<double>{1, 2}, 4) == std::vector<double>{1, 2});
  // Vertices apart keep their values and are no one's neighbours.
  const std::vector<double> inner = laplaceSmoothed(fan, values, 1, borderVertices(fan));
  CHECK(inner == values);  // (vertex 0 has no neighbour left)
  const std::vector<char> one{0, 1, 0, 0, 0, 0};
  const std::vector<double> without = laplaceSmoothed(fan, values, 1, one);
  CHECK(without[1] == 1);
  CHECK(without[0] == doctest::Approx(4 + 9.0 / 6));
  CHECK(without[2] == doctest::Approx(1 + 11.0 / 4));

  // On a closed mesh: a constant stays, the mean weighted by the valences stays, and what
  // alternates is damped.
  const TriMesh sphere = test::icosphere(2, 1.0);
  const std::size_t n = sphere.points.size();
  CHECK(laplaceSmoothed(sphere, std::vector<double>(n, 3.5), 10) == std::vector<double>(n, 3.5));
  std::vector<double> rough(n);
  for (std::size_t v = 0; v < n; ++v) rough[v] = sphere.points[v].z() + (v % 2 ? 0.3 : -0.3);
  const auto spread = [&](const std::vector<double>& x) {
    double worst = 0;
    for (const auto& e : uniqueEdges(sphere)) worst = std::max(worst, std::abs(x[e[0]] - x[e[1]]));
    return worst;
  };
  const std::vector<double> calm = laplaceSmoothed(sphere, rough, 5);
  CHECK(spread(calm) < 0.5 * spread(rough));
  std::vector<int> valence(n, 0);
  for (const auto& e : uniqueEdges(sphere)) {
    ++valence[e[0]];
    ++valence[e[1]];
  }
  double before = 0, after = 0;
  for (std::size_t v = 0; v < n; ++v) {
    before += valence[v] * rough[v];
    after += valence[v] * calm[v];
  }
  CHECK(after == doctest::Approx(before));
}

TEST_CASE("laplaceSmoothedDirections keeps unit vectors, and the normals of a sphere") {
  const TriMesh sphere = test::icosphere(3, 2.0);
  const std::vector<Vec3> normals = vertexNormals(sphere);
  // Disturbed normals come back towards the true ones.
  std::vector<Vec3> rough = normals;
  for (std::size_t v = 0; v < rough.size(); ++v)
    rough[v] = (rough[v] + 0.2 * Vec3(v % 2 ? 1 : -1, v % 3 ? 0.5 : -0.5, v % 5 ? 0.3 : -0.9)).normalized();
  const auto error = [&](const std::vector<Vec3>& x) {
    double worst = 0;
    for (std::size_t v = 0; v < x.size(); ++v) worst = std::max(worst, (x[v] - normals[v]).norm());
    return worst;
  };
  const std::vector<Vec3> calm = laplaceSmoothedDirections(sphere, rough, 4);
  REQUIRE(calm.size() == rough.size());
  for (const Vec3& d : calm) CHECK(d.norm() == doctest::Approx(1.0));
  CHECK(error(calm) < 0.5 * error(rough));
  CHECK(error(laplaceSmoothedDirections(sphere, normals, 4)) < 0.02);
  CHECK(laplaceSmoothedDirections(sphere, rough, 0) == rough);
  // A vector that a pass would make zero stays: two opposite ones on an edge... of a triangle
  // with a third that cancels them.
  const TriMesh triangle{{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}, {{0, 1, 2}}};
  const std::vector<Vec3> opposed{Vec3(1, 0, 0), Vec3(-1, 0, 0), Vec3(-1, 0, 0)};
  const std::vector<Vec3> kept = laplaceSmoothedDirections(triangle, opposed, 1);
  CHECK(kept[0] == Vec3(1, 0, 0));
  CHECK(kept[1].norm() == doctest::Approx(1.0));
}
