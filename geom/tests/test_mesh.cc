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

namespace {
// A flat sheet of n x n squares with its inner vertices pushed about, so that no two triangles
// are alike; z = height(x, y).
template <class Height>
TriMesh unevenSheet(int n, Height height) {
  TriMesh mesh;
  for (int j = 0; j <= n; ++j)
    for (int i = 0; i <= n; ++i) {
      const bool inner = i > 0 && i < n && j > 0 && j < n;
      const double x = i + (inner ? 0.35 * std::sin(7.3 * i + 2.1 * j) : 0.0), y = j + (inner ? 0.35 * std::cos(4.9 * i - 3.7 * j) : 0.0);
      mesh.points.push_back({x, y, height(x, y)});
    }
  for (int j = 0; j < n; ++j)
    for (int i = 0; i < n; ++i) {
      const Index a = Index(j * (n + 1) + i), b = a + 1, c = a + n + 1, d = c + 1;
      mesh.triangles.push_back({a, b, d});
      mesh.triangles.push_back({a, d, c});
    }
  return mesh;
}
}  // namespace

TEST_CASE("laplaceSmoothed: mean value weights") {
  // A fan of four triangles about vertex 0, which is not in the middle; vertex 5 is in no triangle.
  const TriMesh fan{{{0.2, 0.1, 0}, {1, 0, 0}, {0, 1, 0}, {-1, 0, 0}, {0, -1, 0}, {5, 5, 5}},
                    {{0, 1, 2}, {0, 2, 3}, {0, 3, 4}, {0, 4, 1}}};
  const std::vector<double> values{8, 1, 2, 3, 4, 7};
  // The weights of the rim for vertex 0, by their definition.
  double weights[4], total = 0;
  for (int k = 0; k < 4; ++k) {
    const Vec3 to = fan.points[1 + k] - fan.points[0], before = fan.points[1 + (k + 3) % 4] - fan.points[0],
               after = fan.points[1 + (k + 1) % 4] - fan.points[0];
    const auto angle = [](const Vec3& a, const Vec3& b) { return std::acos(a.dot(b) / (a.norm() * b.norm())); };
    weights[k] = (std::tan(angle(to, before) / 2) + std::tan(angle(to, after) / 2)) / to.norm();
    total += weights[k];
  }
  const std::vector<double> once = laplaceSmoothed(fan, values, 1);
  REQUIRE(once.size() == 6);
  CHECK(once[0] == doctest::Approx(4 + 0.5 * (weights[0] * 1 + weights[1] * 2 + weights[2] * 3 + weights[3] * 4) / total));
  // The rim is the border, and stays; so does a vertex without triangles.
  for (int v = 1; v < 6; ++v) CHECK(once[std::size_t(v)] == values[std::size_t(v)]);
  // Two passes are one pass of one pass; none, and a wrong number of values, change nothing.
  CHECK(laplaceSmoothed(fan, values, 2) == laplaceSmoothed(fan, once, 1));
  CHECK(laplaceSmoothed(fan, values, 0) == values);
  CHECK(laplaceSmoothed(fan, values, -3) == values);
  CHECK(laplaceSmoothed(fan, std::vector<double>{1, 2}, 4) == std::vector<double>{1, 2});
  // A vertex apart is not read: without vertex 1 the mean is that of the other three.
  const std::vector<char> one{0, 1, 0, 0, 0, 0};
  const std::vector<double> without = laplaceSmoothed(fan, values, 1, one);
  CHECK(without[0] == doctest::Approx(4 + 0.5 * (weights[1] * 2 + weights[2] * 3 + weights[3] * 4) / (total - weights[0])));
  CHECK(without[1] == 1);
  // A fixed vertex stays (and with nothing left to read, so does one that moves).
  CHECK(laplaceSmoothed(fan, values, 3, {}, std::vector<char>{1, 0, 0, 0, 0, 0}) == values);
  CHECK(laplaceSmoothed(fan, values, 3, borderVertices(fan)) == values);

  // The point of the weights: on a flat mesh, however uneven, a linear function stays as it is ...
  const TriMesh sheet = unevenSheet(10, [](double, double) { return 0.0; });
  const std::size_t n = sheet.points.size();
  std::vector<double> linear(n), rough(n);
  for (std::size_t v = 0; v < n; ++v) {
    linear[v] = 3 * sheet.points[v].x() - 2 * sheet.points[v].y() + 1;
    rough[v] = linear[v];
  }
  const std::vector<char> border = borderVertices(sheet);
  for (std::size_t v = 0; v < n; ++v)
    if (!border[v]) rough[v] += v % 2 ? 0.4 : -0.4;
  const std::vector<double> still = laplaceSmoothed(sheet, linear, 8);
  double off = 0;
  for (std::size_t v = 0; v < n; ++v) off = std::max(off, std::abs(still[v] - linear[v]));
  CHECK(off < 1e-12);
  // ... and what is added to it from vertex to vertex goes; the border stays.
  const std::vector<double> calm = laplaceSmoothed(sheet, rough, 8);
  double before = 0, after = 0;
  for (std::size_t v = 0; v < n; ++v) {
    if (border[v]) {
      CHECK(calm[v] == rough[v]);
      continue;
    }
    before = std::max(before, std::abs(rough[v] - linear[v]));
    after = std::max(after, std::abs(calm[v] - linear[v]));
  }
  CHECK(after < 0.25 * before);
  // Triangles without area are passed over.
  TriMesh degenerate = fan;
  degenerate.triangles.push_back({0, 0, 1});
  degenerate.triangles.push_back({1, 1, 1});
  CHECK(laplaceSmoothed(degenerate, values, 1)[0] == doctest::Approx(once[0]));
  // On a closed mesh a constant stays.
  const TriMesh sphere = test::icosphere(2, 1.0);
  const std::vector<double> constant = laplaceSmoothed(sphere, std::vector<double>(sphere.points.size(), 3.5), 10);
  for (const double x : constant) CHECK(x == doctest::Approx(3.5));
}

TEST_CASE("laplaceSmoothedDirections keeps unit vectors, and the normals of a curved, uneven mesh") {
  // A piece of a cylinder of radius 8 over the uneven sheet: the normals are known.
  const double radius = 8;
  const TriMesh mesh = unevenSheet(12, [radius](double x, double) { return std::sqrt(radius * radius - (x - 6) * (x - 6)); });
  std::vector<Vec3> exact;
  for (const Vec3& p : mesh.points) exact.push_back(Vec3(p.x() - 6, 0, p.z()).normalized());
  const std::vector<char> border = borderVertices(mesh);
  const auto error = [&](const std::vector<Vec3>& x) {
    double worst = 0;
    for (std::size_t v = 0; v < x.size(); ++v)
      if (!border[v]) worst = std::max(worst, (x[v] - exact[v]).norm());
    return worst;
  };
  // Exact normals stay nearly exact: the unevenness of the mesh is not added to them.
  const std::vector<Vec3> kept = laplaceSmoothedDirections(mesh, exact, 6);
  REQUIRE(kept.size() == exact.size());
  for (const Vec3& d : kept) CHECK(d.norm() == doctest::Approx(1.0));
  CHECK(error(kept) < 0.004);
  // Disturbed normals come back towards the true ones.
  std::vector<Vec3> rough = exact;
  for (std::size_t v = 0; v < rough.size(); ++v)
    if (!border[v]) rough[v] = (rough[v] + 0.1 * Vec3(v % 2 ? 1 : -1, v % 3 ? 0.5 : -0.5, 0)).normalized();
  const std::vector<Vec3> calm = laplaceSmoothedDirections(mesh, rough, 6);
  CHECK(error(calm) < 0.35 * error(rough));
  for (std::size_t v = 0; v < calm.size(); ++v)
    if (border[v]) CHECK(calm[v] == rough[v]);
  CHECK(laplaceSmoothedDirections(mesh, rough, 0) == rough);
  // The estimated normals of the mesh are not made worse.
  const std::vector<Vec3> estimated = vertexNormals(mesh);
  CHECK(error(laplaceSmoothedDirections(mesh, estimated, 6)) < error(estimated) + 0.004);
  // A vector that a pass would make zero stays.
  const TriMesh fan{{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {-1, 0, 0}, {0, -1, 0}}, {{0, 1, 2}, {0, 2, 3}, {0, 3, 4}, {0, 4, 1}}};
  const std::vector<Vec3> opposed{Vec3(1, 0, 0), Vec3(-1, 0, 0), Vec3(-1, 0, 0), Vec3(-1, 0, 0), Vec3(-1, 0, 0)};
  CHECK(laplaceSmoothedDirections(fan, opposed, 1)[0] == Vec3(1, 0, 0));
}
