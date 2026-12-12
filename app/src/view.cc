#include <af/view.hh>

#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace af {

Mat4 Camera::viewMatrix() const {
  // The inverse of the rigid camera-to-world transform [R | eye].
  const Eigen::Matrix3d rt = rotation.toRotationMatrix().transpose();
  Mat4 m = Mat4::Identity();
  m.topLeftCorner<3, 3>() = rt;
  m.topRightCorner<3, 1>() = -rt * eye();
  return m;
}

Mat4 Camera::projectionMatrix(double aspect) const {
  // Clip planes that enclose the content sphere wherever the camera orbits,
  // but never put the near plane behind (or too close to) a perspective eye.
  const double margin = 3.0 * sceneRadius;
  const double zFar = distance + margin;
  const double halfHeight = distance * std::tan(0.5 * fovY);  // at the target
  Mat4 m = Mat4::Zero();
  if (orthographic) {
    const double zNear = distance - margin;
    m(0, 0) = 1.0 / (halfHeight * aspect);
    m(1, 1) = 1.0 / halfHeight;
    m(2, 2) = -2.0 / (zFar - zNear);
    m(2, 3) = -(zFar + zNear) / (zFar - zNear);
    m(3, 3) = 1.0;
  } else {
    // Not closer than 5 % of the distance: a tiny near plane wastes almost
    // all depth precision on the space right in front of the eye.
    const double zNear = std::max(distance - margin, 0.05 * distance);
    const double f = 1.0 / std::tan(0.5 * fovY);
    m(0, 0) = f / aspect;
    m(1, 1) = f;
    m(2, 2) = -(zFar + zNear) / (zFar - zNear);
    m(2, 3) = -2.0 * zFar * zNear / (zFar - zNear);
    m(3, 2) = -1.0;
  }
  return m;
}

void Camera::fit(const Box3& box, double aspect) {
  if (box.empty()) return;
  target = box.center();
  sceneRadius = std::max(0.5 * box.diagonal(), 1e-12);
  // The sphere must fit both vertically and horizontally.
  const double halfFovX = std::atan(std::tan(0.5 * fovY) * aspect);
  distance = sceneRadius / std::sin(std::min(0.5 * fovY, halfFovX));
}

void Camera::lookAlong(const Vec3& direction, const Vec3& upHint) {
  if (direction.norm() == 0) return;  // no direction: keep the orientation
  const Vec3 back = -direction.normalized();
  Vec3 r = upHint.cross(back);
  if (r.norm() < 1e-9 * std::max(upHint.norm(), 1e-300)) {
    // The hint is (anti)parallel to the direction: any perpendicular will do.
    r = (std::abs(back.x()) < 0.9 ? Vec3::UnitX() : Vec3::UnitY()).cross(back);
  }
  r.normalize();
  Eigen::Matrix3d m;
  m.col(0) = r;
  m.col(1) = back.cross(r);
  m.col(2) = back;
  rotation = Eigen::Quaterniond(m);
}

void Camera::orbit(double aroundUp, double aroundRight) {
  rotation = rotation * Eigen::AngleAxisd(aroundUp, Vec3::UnitY()) *
             Eigen::AngleAxisd(aroundRight, Vec3::UnitX());
  rotation.normalize();  // keep rounding errors from accumulating over many drags
}

void Camera::pan(double alongRight, double alongUp) {
  target += right() * alongRight + up() * alongUp;
}

void Camera::zoom(double factor) {
  distance = std::max(distance * factor, 1e-9 * sceneRadius);
}

Vec3 View::project(const Vec3& world) const {
  const Vec4 clip = viewProjection() * world.homogeneous();
  if (clip.w() <= 0) return Vec3(0, 0, 2);  // behind the eye
  const Vec3 ndc = clip.head<3>() / clip.w();
  return {rect.x + (0.5 * ndc.x() + 0.5) * rect.w, rect.y + (0.5 - 0.5 * ndc.y()) * rect.h,
          0.5 * ndc.z() + 0.5};
}

Vec3 View::unproject(const Vec3& p) const {
  const Vec4 ndc((p.x() - rect.x) / rect.w * 2.0 - 1.0, 1.0 - (p.y() - rect.y) / rect.h * 2.0,
                 2.0 * p.z() - 1.0, 1.0);
  const Vec4 world = viewProjection().inverse() * ndc;
  return world.head<3>() / world.w();
}

Ray View::ray(const Vec2& pixel) const {
  const Vec3 start = unproject({pixel.x(), pixel.y(), 0.0});
  const Vec3 end = unproject({pixel.x(), pixel.y(), 1.0});
  return {start, (end - start).normalized()};
}

double View::worldPerPixel(const Vec3& at) const {
  const double depth = camera.orthographic ? camera.distance : (at - camera.eye()).dot(camera.forward());
  return 2.0 * depth * std::tan(0.5 * camera.fovY) / std::max(rect.h, 1.0f);
}

void View::zoomAt(const Vec2& pixel, double factor) {
  if (!(factor > 0) || !std::isfinite(factor)) return;
  const double depth = project(camera.target).z();
  const Vec3 before = unproject({pixel.x(), pixel.y(), depth});
  camera.zoom(factor);
  const Vec3 after = unproject({pixel.x(), pixel.y(), project(camera.target).z()});
  if (before.allFinite() && after.allFinite()) camera.target += before - after;
}

bool View::navigate(bool hovered) {
  const ImGuiIO& io = ImGui::GetIO();
  bool changed = false;

  // Start a drag when a button goes down over the view.  Modified left clicks
  // belong to editing tools, not to the camera.
  if (dragButton_ < 0 && hovered) {
    for (int button = 0; button < 3; ++button) {
      const bool editing = button == ImGuiMouseButton_Left && (io.KeyShift || io.KeyCtrl);
      if (ImGui::IsMouseClicked(button) && !editing) dragButton_ = button;
    }
  }
  if (dragButton_ >= 0 && !ImGui::IsMouseDown(dragButton_)) dragButton_ = -1;

  const ImVec2 d = io.MouseDelta;
  if (dragButton_ >= 0 && (d.x != 0 || d.y != 0)) {
    if (dragButton_ == ImGuiMouseButton_Left && !flat) {
      // One full view height of mouse travel turns the camera by 180 degrees.
      const double k = 3.14159265358979 / std::max(rect.h, 1.0f);
      camera.orbit(-d.x * k, -d.y * k);
    } else if (dragButton_ != ImGuiMouseButton_Middle) {
      const double wpp = worldPerPixel(camera.target);  // the target follows the cursor
      camera.pan(-d.x * wpp, d.y * wpp);
    } else {
      camera.zoom(std::exp(0.005 * d.y));
    }
    changed = true;
  }
  if (hovered && io.MouseWheel != 0) {
    const double factor = std::exp(-0.12 * io.MouseWheel);
    if (flat) zoomAt({io.MousePos.x, io.MousePos.y}, factor);
    else camera.zoom(factor);
    changed = true;
  }
  return changed;
}

}  // namespace af
