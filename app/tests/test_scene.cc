// Scene: field ranges and their cache.  None of this needs a window.
#include <af/scene.hh>

#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace {
// A flat square of two triangles carrying one custom field.
std::shared_ptr<af::MeshObject> square(af::Scene& scene, double value) {
  af::TriMesh mesh;
  mesh.points = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}};
  mesh.triangles = {{0, 1, 2}, {0, 2, 3}};
  auto object = scene.add<af::MeshObject>("square", std::move(mesh));
  object->setField("f", {0.0, value, 2 * value, value});
  return object;
}

af::Style minMaxOf(const char* field) {
  af::Style style;
  style.shading = af::Shading::Field;
  style.field = field;
  style.rangeMode = af::RangeMode::MinMax;
  return style;
}
}  // namespace

TEST_CASE("the field range follows the objects") {
  af::Scene scene;
  const af::Style style = minMaxOf("f");
  auto a = square(scene, 1.0);
  CHECK(scene.fieldRange(style).max == 2.0);

  // A changed field is noticed ...
  a->setField("f", {0.0, 5.0, -1.0, 2.0});
  CHECK(scene.fieldRange(style).min == -1.0);
  CHECK(scene.fieldRange(style).max == 5.0);

  // ... and so is an object that replaces another, again and again: the new
  // one may well live at the address of the old one.
  for (int i = 1; i <= 20; ++i) {
    scene.clear();
    a.reset();
    square(scene, double(i));
    CHECK(scene.fieldRange(style).max == 2.0 * i);
  }
}

TEST_CASE("hidden objects and missing fields do not count") {
  af::Scene scene;
  auto a = square(scene, 1.0);
  auto b = square(scene, 10.0);
  const af::Style style = minMaxOf("f");
  CHECK(scene.fieldRange(style).max == 20.0);
  b->visible = false;
  CHECK(scene.fieldRange(style).max == 2.0);
  CHECK(scene.fieldRange(minMaxOf("no such field")).max == 0.0);

  af::Style manual = style;
  manual.rangeMode = af::RangeMode::Manual;
  manual.range = {-3.0, 4.0};
  CHECK(scene.fieldRange(manual).min == -3.0);
}

TEST_CASE("revisions are unique across objects") {
  af::Scene scene;
  auto a = square(scene, 1.0);
  auto b = square(scene, 1.0);
  CHECK(a->revision() != b->revision());
  const auto before = a->revision();
  a->setField("g", {1, 2, 3, 4});
  CHECK(a->revision() != before);
  CHECK(a->revision() != b->revision());
}

TEST_CASE("mesh objects reject data of the wrong size") {
  af::Scene scene;
  auto a = square(scene, 1.0);
  CHECK_THROWS_AS(a->setField("f", {1.0, 2.0}), af::Error);
  CHECK_THROWS_AS(a->setPoints({{0, 0, 0}}), af::Error);
  a->setPoints({{0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}});
  CHECK(a->field("f").size() == 4);  // custom fields survive a move of the vertices
  CHECK(a->bounds().min.z() == 1.0);
}

TEST_CASE("smoothing: the curvatures and normals estimated from a mesh, and nothing else") {
  // A bumpy sheet of 12 x 12 squares.
  af::TriMesh mesh;
  const int n = 12;
  for (int j = 0; j <= n; ++j)
    for (int i = 0; i <= n; ++i) mesh.points.push_back({double(i), double(j), 0.3 * std::sin(1.7 * i) * std::cos(2.3 * j)});
  for (int j = 0; j < n; ++j)
    for (int i = 0; i < n; ++i) {
      const af::Index a = af::Index(j * (n + 1) + i), b = a + 1, c = a + n + 1, d = c + 1;
      mesh.triangles.push_back({a, b, d});
      mesh.triangles.push_back({a, d, c});
    }
  af::Scene scene;
  auto object = scene.add<af::MeshObject>("sheet", mesh);
  const auto vector = [](std::span<const double> values) { return std::vector<double>(values.begin(), values.end()); };

  // Without passes: the field; with: the smoothed one of the geometry kernel.
  for (const char* name : {"mean", "gauss"}) {
    const std::vector<double> raw = vector(object->field(name));
    CHECK(vector(object->shownField(name, 0)) == raw);
    // (Off the border; a vertex of the border has the mean of its neighbours off it.)
    const std::vector<char> border = af::borderVertices(mesh);
    for (const int passes : {3, 1}) {
      const std::vector<double> expected = af::laplaceSmoothed(mesh, raw, passes, border);
      const std::vector<double> shown = vector(object->shownField(name, passes));
      REQUIRE(shown.size() == raw.size());
      std::size_t different = 0, changed = 0;
      for (std::size_t v = 0; v < raw.size(); ++v)
        if (!border[v]) {
          different += shown[v] != expected[v];
          changed += shown[v] != raw[v];
        }
      CHECK(different == 0);
      CHECK(changed > 50);
    }
    // (Vertex 0 is a corner of the sheet with one neighbour off the border, vertex n + 2; vertex 1 has two.)
    const std::vector<double> shown = vector(object->shownField(name, 3));
    CHECK(shown[0] == shown[std::size_t(n) + 2]);
    CHECK(shown[1] == doctest::Approx((shown[std::size_t(n) + 2] + shown[std::size_t(n) + 3]) / 2));
    CHECK(vector(object->field(name)) == raw);  // (the field itself stays)
  }
  // The range of the field is that of what is shown.
  af::Style style = minMaxOf("mean");
  const af::Range rough = scene.fieldRange(style);
  style.smoothing = 5;
  const af::Range calm = scene.fieldRange(style);
  CHECK(calm.max - calm.min < rough.max - rough.min);
  const std::vector<double> shown = vector(object->shownField("mean", 5));
  CHECK(calm.max == *std::max_element(shown.begin(), shown.end()));
  style.smoothing = 0;
  CHECK(scene.fieldRange(style).max == rough.max);

  // The normals: smoothed if they were estimated, as they are if they were given.
  CHECK(object->shownNormals(0).data() == object->normals().data());
  const std::span<const af::Vec3> smooth = object->shownNormals(4);
  const std::vector<af::Vec3> expected = af::laplaceSmoothedDirections(mesh, object->normals(), 4);
  REQUIRE(smooth.size() == expected.size());
  CHECK(std::equal(smooth.begin(), smooth.end(), expected.begin()));
  CHECK(!std::equal(smooth.begin(), smooth.end(), object->normals().begin()));

  // Moved vertices: everything follows.
  std::vector<af::Vec3> flat = mesh.points;
  for (af::Vec3& p : flat) p.z() = 0;
  object->setPoints(flat);
  for (const double h : object->shownField("mean", 3)) CHECK(h == 0.0);
  for (const af::Vec3& normal : object->shownNormals(4)) CHECK(normal == af::Vec3(0, 0, 1));

  // A field attached under the name of a curvature, and normals given, are no estimates.
  std::vector<double> given(mesh.points.size());
  for (std::size_t v = 0; v < given.size(); ++v) given[v] = v % 2 ? 1.0 : -1.0;
  object->setField("mean", given);
  CHECK(vector(object->shownField("mean", 7)) == given);
  object->setField("height", given);
  CHECK(vector(object->shownField("height", 7)) == given);
  std::vector<af::Vec3> normals(mesh.points.size());
  for (std::size_t v = 0; v < normals.size(); ++v) normals[v] = v % 2 ? af::Vec3(1, 0, 0) : af::Vec3(0, 1, 0);
  object->setMesh(mesh, normals);
  CHECK(std::equal(normals.begin(), normals.end(), object->shownNormals(4).begin()));
}

TEST_CASE("a field with a least value: its range, its centre, and vertices without a value") {
  af::Scene scene;
  auto a = square(scene, 1.0);
  af::Style style;
  style.shading = af::Shading::Field;
  style.field = "d";
  style.rangeMode = af::RangeMode::Robust;
  style.cutoff = 0.0;
  // A signed field: symmetric about 0, green at 0.
  a->setField("d", {0.5, 3.0, 1.0, 2.0});
  CHECK(scene.fieldRange(style).min == -3.0);
  CHECK(scene.fieldRange(style).max == 3.0);
  CHECK(scene.fieldCenter(style, scene.fieldRange(style)) == 0.0);
  CHECK(!scene.fieldInfo("d").floor);
  CHECK(scene.fieldInfo("d").label.empty());
  // The same values as a field from 0 up: from 0, green in the middle.
  a->setField("d", {0.5, 3.0, 1.0, 2.0}, {0.0, "distortion"});
  CHECK(scene.fieldRange(style).min == 0.0);
  CHECK(scene.fieldRange(style).max == 3.0);
  CHECK(scene.fieldCenter(style, scene.fieldRange(style)) == 1.5);
  CHECK(scene.fieldInfo("d").floor == 0.0);
  CHECK(scene.fieldInfo("d").label == "distortion");
  // No value at a vertex: not in the range, of either kind.
  a->setField("d", {0.5, af::kNoValue, 1.0, 2.0}, {0.0, ""});
  CHECK(scene.fieldRange(style).max == 2.0);
  style.rangeMode = af::RangeMode::MinMax;
  CHECK(scene.fieldRange(style).min == 0.5);
  CHECK(scene.fieldRange(style).max == 2.0);
  // A manual range keeps its ends; the centre of a floored field is its middle.
  style.rangeMode = af::RangeMode::Manual;
  style.range = {1.0, 4.0};
  CHECK(scene.fieldCenter(style, scene.fieldRange(style)) == 2.5);
  // Set again without the information: a signed field again.  Other fields say nothing.
  a->setField("d", {0.5, 3.0, 1.0, 2.0});
  CHECK(!scene.fieldInfo("d").floor);
  CHECK(!scene.fieldInfo("f").floor);
  CHECK(!scene.fieldInfo("mean").floor);
  CHECK_THROWS_AS(a->setField("d", {1, 2, 3, 4}, {af::kNoValue, ""}), af::Error);
  // An object that is hidden has no say.
  a->setField("d", {0.5, 3.0, 1.0, 2.0}, {0.0, "distortion"});
  a->visible = false;
  CHECK(!scene.fieldInfo("d").floor);
}
