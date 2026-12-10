// Scene: field ranges and their cache.  None of this needs a window.
#include <af/scene.hh>

#include <doctest.h>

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
