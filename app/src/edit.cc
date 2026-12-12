#include <af/edit.hh>

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace af {
namespace {

// Closest point on the line (linePoint, lineDirection) to the line of `ray`.
// Returns linePoint when the two are (nearly) parallel.
Vec3 closestPointOnLine(const Vec3& linePoint, const Vec3& lineDirection, const Ray& ray) {
  const double a = lineDirection.dot(lineDirection);
  const double b = lineDirection.dot(ray.direction);
  const double c = ray.direction.dot(ray.direction);
  const Vec3 w = linePoint - ray.origin;
  const double d = lineDirection.dot(w), e = ray.direction.dot(w);
  const double denominator = a * c - b * b;
  if (denominator < 1e-7) return linePoint;
  return linePoint + lineDirection * ((b * e - c * d) / denominator);
}

// Distance from p to the segment ab, all in pixels.
double distanceToSegment(const Vec2& p, const Vec2& a, const Vec2& b) {
  const Vec2 ab = b - a;
  const double length2 = ab.squaredNorm();
  const double t = length2 > 0 ? std::clamp((p - a).dot(ab) / length2, 0.0, 1.0) : 0.0;
  return (p - (a + t * ab)).norm();
}

// The directions a handle is dragged along, as the editor uses them: at most
// three unit vectors (what an object gives is normalized; what has no
// direction is left out).
std::vector<Vec3> axesOf(const Object& object, std::size_t handle) {
  std::vector<Vec3> axes;
  for (const Vec3& axis : object.handleAxes(handle)) {
    const double length = axis.norm();
    if (axes.size() < 3 && std::isfinite(length) && length > 0) axes.push_back(axis / length);
  }
  return axes;
}

}  // namespace

std::optional<Vec3> HandleEditor::selectedPosition(const Style& style) const {
  const auto object = object_.lock();
  if (!object) return std::nullopt;
  const auto handles = object->handles(style);
  if (handle_ >= handles.size()) return std::nullopt;
  return handles[handle_];
}

void HandleEditor::clear() {
  object_.reset();
  drag_ = Drag::None;
}

double HandleEditor::arrowLength(const View& view) const {
  // A tenth of the view's diagonal, measured at the depth of the handle.
  return 0.1 * std::hypot(view.rect.w, view.rect.h) * view.worldPerPixel(position_);
}

int HandleEditor::pickAxis(const View& view, const Vec2& mouse) const {
  const double length = arrowLength(view);
  const Vec3 base = view.project(position_);
  int best = -1;
  double bestDistance = pickRadius;
  for (int axis = 0; axis < int(axes_.size()); ++axis) {
    const Vec3 tip = view.project(position_ + length * axes_[std::size_t(axis)]);
    if (base.z() > 1 || tip.z() > 1) continue;  // behind the eye
    const double d = distanceToSegment(mouse, base.head<2>(), tip.head<2>());
    if (d <= bestDistance) {
      bestDistance = d;
      best = axis;
    }
  }
  return best;
}

HandleEditor::Result HandleEditor::update(Scene& scene, const View& view, const Style& style,
                                          bool hovered) {
  const ImGuiIO& io = ImGui::GetIO();
  const Vec2 mouse(io.MousePos.x, io.MousePos.y);
  const bool select = io.KeyShift || clickSelects;
  Result result;

  // Re-read the selected handle: the object may have changed or disappeared.
  std::shared_ptr<Object> object = object_.lock();
  if (object) {
    const auto handles = object->handles(style);
    const bool alive = object->visible && handle_ < handles.size() &&
                       std::find(scene.objects.begin(), scene.objects.end(), object) != scene.objects.end();
    if (alive) {
      position_ = handles[handle_];
      axes_ = axesOf(*object, handle_);
    } else {
      clear();
      object.reset();
    }
  }

  // A drag in progress.
  if (drag_ != Drag::None) {
    if (!object || !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      drag_ = Drag::None;
      return result;
    }
    result.captured = true;
    if (io.MouseDelta.x == 0 && io.MouseDelta.y == 0) return result;
    Vec3 target = position_;
    if (drag_ == Drag::Axis) {
      // Only the handle's coordinate along the axis is set: where the object
      // has put the handle otherwise stays.
      const Vec3 p = closestPointOnLine(grabbed_, axis_, view.ray(mouse));
      const Vec3 wanted = origin_ + (p - grabbed_).dot(axis_) * axis_;
      target += (wanted - position_).dot(axis_) * axis_;
    } else {
      // Follow the cursor at the handle's current depth (keeping the handle
      // where it was grabbed, if it was grabbed off its centre).
      target = view.unproject({mouse.x() + grab_.x(), mouse.y() + grab_.y(), view.project(position_).z()});
    }
    if (target.allFinite() && target != position_) {
      object->moveHandle(handle_, target);
      position_ = target;
      result.modified = true;
    }
    return result;
  }

  if (!hovered || !ImGui::IsMouseClicked(ImGuiMouseButton_Left)) return result;

  // Direct manipulation: the handle under the cursor is selected and dragged.
  if (direct) {
    std::shared_ptr<Object> hit;
    std::size_t handle = 0;
    if (pick(scene, view, style, mouse, hit, handle)) {
      object_ = hit;
      handle_ = handle;
      position_ = hit->handles(style)[handle];
      axes_.clear();
      drag_ = Drag::Screen;
      grab_ = view.project(position_).head<2>() - mouse;
      result.captured = true;
    } else {
      clear();  // empty space: the press is free for the camera
    }
    return result;
  }

  // Start a drag of the selected handle.
  if (object && io.KeyCtrl) {
    drag_ = Drag::Screen;
    grab_ = Vec2::Zero();  // the handle comes to the cursor
    result.captured = true;
    return result;
  }
  if (!select) return result;
  if (object) {
    if (const int axis = pickAxis(view, mouse); axis >= 0) {
      drag_ = Drag::Axis;
      axis_ = axes_[std::size_t(axis)];
      grabbed_ = closestPointOnLine(position_, axis_, view.ray(mouse));
      origin_ = position_;
      result.captured = true;
      return result;
    }
  }

  // Select the handle under the cursor.
  std::shared_ptr<Object> bestObject;
  std::size_t bestHandle = 0;
  pick(scene, view, style, mouse, bestObject, bestHandle);
  if (bestObject) {
    object_ = bestObject;
    handle_ = bestHandle;
    position_ = bestObject->handles(style)[bestHandle];
    axes_ = axesOf(*bestObject, bestHandle);
    result.captured = true;
  } else {
    clear();  // clicked empty space; the click is free for the camera
  }
  return result;
}

bool HandleEditor::pick(const Scene& scene, const View& view, const Style& style, const Vec2& mouse,
                        std::shared_ptr<Object>& object, std::size_t& handle) const {
  object.reset();
  double bestDepth = std::numeric_limits<double>::infinity();
  for (const auto& candidate : scene.objects) {
    if (!candidate->visible) continue;
    const auto handles = candidate->handles(style);
    for (std::size_t i = 0; i < handles.size(); ++i) {
      const Vec3 p = view.project(handles[i]);
      if (p.z() < 0 || p.z() > 1 || p.z() >= bestDepth) continue;
      if ((p.head<2>() - mouse).squaredNorm() > double(pickRadius) * pickRadius) continue;
      object = candidate;
      handle = i;
      bestDepth = p.z();
    }
  }
  return object != nullptr;
}

void HandleEditor::draw(Renderer& renderer, const View& view) {
  if (object_.expired() || direct) return;  // (direct manipulation has no arrows)
  const double length = arrowLength(view);
  // Red, green, blue for the first, second and third axis.
  for (std::size_t axis = 0; axis < axes_.size(); ++axis)
    renderer.drawArrow(position_, position_ + length * axes_[axis], Vec3::Unit(Eigen::Index(axis)));
}

}  // namespace af
