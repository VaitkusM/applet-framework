// Camera and View: how a scene is looked at, and where on screen it appears.
#pragma once

#include <af/geom/types.hh>

#include <Eigen/Geometry>

namespace af {

using Mat4 = Eigen::Matrix4d;

// A ray with unit direction.
struct Ray {
  Vec3 origin;
  Vec3 direction;
};

// An orbiting camera: it looks at `target` from `distance` away, oriented by
// `rotation`.  The same parameters describe a perspective and an orthographic
// projection, so switching between them keeps the apparent size at the target.
class Camera {
public:
  Vec3 target = Vec3::Zero();
  // Camera-to-world rotation: its columns are the camera's right, up and
  // backward (towards the viewer) axes in world space.
  Eigen::Quaterniond rotation = Eigen::Quaterniond::Identity();
  double distance = 3.0;             // from the eye to the target
  double fovY = 0.785398163397448;   // vertical field of view in radians (45 degrees)
  bool orthographic = false;
  double sceneRadius = 1.0;          // radius of the content around `target`; sets the clip planes

  Vec3 eye() const { return target + rotation * Vec3(0, 0, distance); }
  Vec3 right() const { return rotation * Vec3::UnitX(); }
  Vec3 up() const { return rotation * Vec3::UnitY(); }
  Vec3 forward() const { return rotation * -Vec3::UnitZ(); }

  Mat4 viewMatrix() const;                        // world -> eye
  Mat4 projectionMatrix(double aspect) const;     // eye -> clip, OpenGL conventions

  // Frame `box` so that its bounding sphere is entirely visible, keeping the
  // current orientation.  `aspect` is width / height of the viewport.
  void fit(const Box3& box, double aspect);
  // Look in `direction` with `upHint` pointing up on screen (neither needs to
  // be normalised).  If they are parallel some other up direction is chosen;
  // a zero direction is ignored.
  void lookAlong(const Vec3& direction, const Vec3& upHint);
  // Rotate about the target by the given angles (radians) around the camera's
  // up and right axes: a free trackball without a preferred "up".
  void orbit(double aroundUp, double aroundRight);
  // Move the target by world-space distances along the camera's right and up axes.
  void pan(double alongRight, double alongUp);
  // Multiply the distance to the target (factor < 1 zooms in).
  void zoom(double factor);
};

// A rectangle in logical (CSS / window) pixels, origin at the top-left corner
// of the window, y pointing down — the coordinate system of Dear ImGui.
struct Rect {
  float x = 0, y = 0, w = 0, h = 0;
  bool contains(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

// A camera together with the screen rectangle it renders into.  All "pixel"
// coordinates below are logical pixels in window space, as used by Dear ImGui,
// so mouse positions can be passed in directly.
class View {
public:
  Rect rect;
  Camera camera;
  // A view of a plane — a drawing rather than a scene: the mouse never turns
  // the camera.  The left button pans like the right one, and zooming keeps
  // the point under the pointer where it is.  (Set the camera up for it
  // once: orthographic, looking at the plane, e.g. lookAlong({0, 0, -1},
  // {0, 1, 0}) for the xy plane.)
  bool flat = false;

  double aspect() const { return rect.h > 0 ? double(rect.w) / double(rect.h) : 1.0; }
  Mat4 viewProjection() const { return camera.projectionMatrix(aspect()) * camera.viewMatrix(); }

  // World point -> (pixel x, pixel y, depth).  Depth is 0 at the near and 1 at
  // the far plane; points behind a perspective camera get depth > 1.
  Vec3 project(const Vec3& world) const;
  // Inverse of project().
  Vec3 unproject(const Vec3& pixelAndDepth) const;
  // The ray through a pixel, starting on the near plane.
  Ray ray(const Vec2& pixel) const;
  // World-space length that one pixel covers at the depth of `at`.
  double worldPerPixel(const Vec3& at) const;

  void fit(const Box3& box) { camera.fit(box, aspect()); }
  // Zoom by `factor` (< 1 zooms in) so that what is seen at `pixel` — at the
  // depth of the camera's target — stays there.
  void zoomAt(const Vec2& pixel, double factor);

  // Apply this frame's mouse input (read from Dear ImGui) to the camera:
  // left drag orbits, right drag pans, middle drag or the wheel zooms (a
  // `flat` view: left and right drag pan, the wheel zooms at the pointer).
  // `hovered` says whether the pointer is over this view and not over a
  // widget; a drag that started in the view continues outside it.  Left drags
  // with Shift or Ctrl held are left to the caller (used for editing).
  // Returns true if the camera changed.
  bool navigate(bool hovered);

private:
  int dragButton_ = -1;  // ImGui mouse button of the drag in progress, or -1
};

}  // namespace af
