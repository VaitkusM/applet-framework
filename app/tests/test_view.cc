// Camera and View: projection round trips and framing.
#include <af/view.hh>

#include <doctest.h>

#include <cmath>

using af::Vec2;
using af::Vec3;

namespace {
af::View makeView(bool orthographic) {
  af::View view;
  view.rect = {100, 50, 800, 600};
  view.camera.orthographic = orthographic;
  view.camera.lookAlong({-1, -2, -3}, {0, 0, 1});
  af::Box3 box;
  box.extend(Vec3(-1, -2, -3));
  box.extend(Vec3(4, 5, 6));
  view.fit(box);
  return view;
}
}  // namespace

TEST_CASE("project and unproject are inverse") {
  for (bool orthographic : {false, true}) {
    const af::View view = makeView(orthographic);
    for (const Vec3& p : {Vec3(0, 0, 0), Vec3(4, 5, 6), Vec3(-1, 3, 2)}) {
      const Vec3 pixel = view.project(p);
      CHECK(pixel.z() > 0);
      CHECK(pixel.z() < 1);
      CHECK((view.unproject(pixel) - p).norm() < 1e-9);
    }
  }
}

TEST_CASE("the target projects to the centre of the view") {
  for (bool orthographic : {false, true}) {
    const af::View view = makeView(orthographic);
    const Vec3 pixel = view.project(view.camera.target);
    CHECK(pixel.x() == doctest::Approx(100 + 400));
    CHECK(pixel.y() == doctest::Approx(50 + 300));
  }
}

TEST_CASE("fit makes the whole box visible") {
  for (bool orthographic : {false, true}) {
    const af::View view = makeView(orthographic);
    for (int corner = 0; corner < 8; ++corner) {
      const Vec3 p(corner & 1 ? 4 : -1, corner & 2 ? 5 : -2, corner & 4 ? 6 : -3);
      const Vec3 pixel = view.project(p);
      CHECK(view.rect.contains(float(pixel.x()), float(pixel.y())));
      CHECK(pixel.z() > 0);
      CHECK(pixel.z() < 1);
    }
  }
}

TEST_CASE("rays pass through the points they were aimed at") {
  for (bool orthographic : {false, true}) {
    const af::View view = makeView(orthographic);
    const Vec3 p(1, 2, 0.5);
    const Vec3 pixel = view.project(p);
    const af::Ray ray = view.ray(Vec2(pixel.x(), pixel.y()));
    CHECK(ray.direction.norm() == doctest::Approx(1.0));
    CHECK((p - ray.origin).cross(ray.direction).norm() < 1e-9);  // p lies on the ray
  }
}

TEST_CASE("worldPerPixel matches the projection") {
  for (bool orthographic : {false, true}) {
    const af::View view = makeView(orthographic);
    const Vec3 p = view.camera.target;
    const double step = view.worldPerPixel(p);
    const Vec3 moved = view.project(p + view.camera.right() * step);
    CHECK(moved.x() - view.project(p).x() == doctest::Approx(1.0).epsilon(1e-6));
  }
}

TEST_CASE("lookAlong copes with degenerate input") {
  af::Camera camera;
  camera.lookAlong({0, 0, -1}, {0, 1, 0});
  // Up parallel to the direction: still a proper rotation looking that way.
  camera.lookAlong({0, -1, 0}, {0, 1, 0});
  CHECK((camera.forward() - Vec3(0, -1, 0)).norm() < 1e-12);
  CHECK(camera.rotation.norm() == doctest::Approx(1.0));
  CHECK(camera.right().dot(camera.up()) == doctest::Approx(0.0));
  // No direction at all: nothing changes.
  const Vec3 before = camera.forward();
  camera.lookAlong({0, 0, 0}, {0, 1, 0});
  CHECK((camera.forward() - before).norm() == 0.0);
}

TEST_CASE("camera orientation helpers") {
  af::Camera camera;
  camera.lookAlong({0, 0, 1}, {1, 0, 0});
  CHECK((camera.forward() - Vec3(0, 0, 1)).norm() < 1e-12);
  CHECK((camera.up() - Vec3(1, 0, 0)).norm() < 1e-12);
  // The eye sits `distance` behind the target.
  CHECK((camera.eye() - (camera.target - camera.forward() * camera.distance)).norm() < 1e-12);
  // Orbiting keeps the distance to the target.
  camera.orbit(0.3, -0.2);
  CHECK((camera.eye() - camera.target).norm() == doctest::Approx(camera.distance));
  // Perspective and orthographic agree on the size of things at the target.
  af::View view;
  view.rect = {0, 0, 640, 480};
  view.camera = camera;
  const double perspective = view.worldPerPixel(camera.target);
  view.camera.orthographic = true;
  CHECK(view.worldPerPixel(camera.target) == doctest::Approx(perspective));
}

TEST_CASE("zoomAt keeps what is under the pointer there") {
  af::View view;
  view.rect = {40, 20, 800, 600};
  view.flat = true;
  view.camera.orthographic = true;
  view.camera.lookAlong({0, 0, -1}, {0, 1, 0});
  view.camera.target = {3, -2, 0};
  view.camera.distance = 50;
  for (bool orthographic : {true, false}) {
    view.camera.orthographic = orthographic;
    for (const af::Vec2& pixel : {af::Vec2(40, 20), af::Vec2(440, 320), af::Vec2(700, 95)}) {
      const double depth = view.project(view.camera.target).z();
      const af::Vec3 before = view.unproject({pixel.x(), pixel.y(), depth});
      const double span = view.worldPerPixel(view.camera.target);
      view.zoomAt(pixel, 0.5);
      CHECK(view.worldPerPixel(view.camera.target) == doctest::Approx(0.5 * span));
      const af::Vec3 after = view.unproject({pixel.x(), pixel.y(), view.project(view.camera.target).z()});
      CHECK((after - before).norm() < 1e-9 * (1 + before.norm()));
      CHECK(std::abs(view.camera.target.z()) < 1e-9);  // the target stays in the plane
      view.zoomAt(pixel, 2.0);
    }
  }
  // Not a factor: nothing happens.
  const af::Camera was = view.camera;
  view.zoomAt({100, 100}, 0.0);
  view.zoomAt({100, 100}, -1.0);
  view.zoomAt({100, 100}, std::nan(""));
  CHECK(view.camera.distance == was.distance);
  CHECK(view.camera.target == was.target);
}
