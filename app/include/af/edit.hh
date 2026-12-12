// HandleEditor: pick a handle of a scene object and drag it.
//
// The interaction follows the reference viewer:
//   * Shift + click on a handle selects it and shows its axis arrows: along
//     the coordinate axes, or what the object gives (Object::handleAxes).
//   * Shift + drag on an arrow moves the handle along that axis.
//   * Ctrl + drag (Cmd + drag on macOS) moves the handle in the screen plane.
//   * Shift + click on another handle selects that one; on empty space it
//     clears the selection.
// With `clickSelects` set (useful on touch screens) a plain click or drag acts
// like its Shift variant.
//
// With `direct` set the handles are moved like the points of a drawing:
// pressing the left button on a handle selects it and drags it at once,
// parallel to the screen, with no modifier key and no arrows.  That is the
// way to edit in a view of a plane (View::flat), where "parallel to the
// screen" is "in the plane".
#pragma once

#include <af/scene.hh>

#include <memory>
#include <optional>
#include <vector>

namespace af {

class HandleEditor {
public:
  bool clickSelects = false;
  bool direct = false;
  float pickRadius = 8.0f;  // in pixels

  // What update() did this frame.
  struct Result {
    bool captured = false;  // the mouse was used for editing: do not move the camera
    bool modified = false;  // a handle was moved
  };

  // Process this frame's mouse input (read from Dear ImGui).  `hovered` says
  // whether the pointer is over the view and not over a widget.
  Result update(Scene& scene, const View& view, const Style& style, bool hovered);
  // Draw the axis arrows at the selected handle (depth-tested like the scene).
  void draw(Renderer& renderer, const View& view);

  // The object and handle index currently selected, or {null, 0}.
  std::shared_ptr<Object> selectedObject() const { return object_.lock(); }
  std::size_t selectedHandle() const { return handle_; }
  // Where the selected handle is, or nothing if there is no selection or the
  // object no longer offers that handle under `style`.
  std::optional<Vec3> selectedPosition(const Style& style) const;
  void clear();
  // The selected object has numbered its handles anew — it offers more of
  // them, or fewer — and the selected one is now handle `handle`.  The
  // selection, and a drag in progress, go on with it.  (Without this call
  // the selection stays with the number, i.e. goes to another handle.)
  void renumber(std::size_t handle) { handle_ = handle; }

private:
  enum class Drag { None, Axis, Screen };
  // The handle under `mouse`: of all within the pick radius, the one closest
  // to the viewer.  False if there is none.
  bool pick(const Scene& scene, const View& view, const Style& style, const Vec2& mouse,
            std::shared_ptr<Object>& object, std::size_t& handle) const;

  double arrowLength(const View& view) const;
  int pickAxis(const View& view, const Vec2& mouse) const;

  std::weak_ptr<Object> object_;
  std::size_t handle_ = 0;
  Vec3 position_ = Vec3::Zero();  // of the selected handle

  std::vector<Vec3> axes_;        // of the selected handle: Object::handleAxes(), at most three

  Drag drag_ = Drag::None;
  Vec3 axis_ = Vec3::UnitX();     // Drag::Axis: the direction dragged along (as it was at drag start)
  Vec3 grabbed_ = Vec3::Zero();   // Drag::Axis: point of the axis under the cursor at drag start
  Vec3 origin_ = Vec3::Zero();    // Drag::Axis: handle position at drag start
  Vec2 grab_ = Vec2::Zero();      // Drag::Screen: from the cursor to the handle, in pixels, at drag start
};

}  // namespace af
