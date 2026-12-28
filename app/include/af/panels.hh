// Ready-made Dear ImGui panels for the framework's own types.  Each function
// emits widgets into the current window and returns true if the user changed
// something.
#pragma once

#include <af/scene.hh>

#include <imgui.h>

namespace af::panels {

// Shading mode, solid / wireframe / control net toggles, and the options of
// the selected mode (field, colour map and range; slicing direction and
// density).  `fields` lists the scalar fields offered for Shading::Field.
// `controlNetToggle`: whether the "Control net" checkbox (Style::handles) is
// among them — an applet with its own switches for its control structures
// leaves it out.  `scene`: what the style is shown on; with it, a change of
// the range to "Manual" starts from the range that was in effect (the
// robust or the min - max one of the scene) instead of the last manual one.
// The colours of the field that `style` shows, with their values to the
// right of them: a bar in `view` (pixels) where style.colorBarPlace says,
// drawn behind the windows.  `range` and
// `center` as the scene has them (Scene::fieldRange, fieldCenter); `title`
// is written over it.  Nothing unless style.shading is Shading::Field.
void colorBar(const Style& style, Range range, double center, const Rect& view, std::string_view title);

bool display(Style& style, std::span<const char* const> fields = {}, bool controlNetToggle = true,
             const Scene* scene = nullptr);

// How control structures and curves are drawn: as spheres and cylinders or
// as flat dots and lines, their sizes (kept within af::limits) and opacity.
bool markers(Style& style);

// markers(), plus the opacity of the surface and the colours of the surface,
// the control points and the control net.
bool appearance(Style& style);

// A slider for an opacity in [0, 1].
bool opacity(const char* label, double& value);

// A colour editor for a Vec3 with components in [0, 1].
bool color(const char* label, Vec3& value);

// The list of objects with visibility checkboxes.  Returns true on change.
bool objects(Scene& scene);

// A plot of functions: polylines in a rectangle of the current window.
struct PlotLine {
  std::span<const Vec2> points;  // in the coordinates of the plot
  Vec3 color{0.0, 0.0, 0.0};
  float width = 1.5f;            // in pixels
};
// Draws `lines` into a box of `size` logical pixels (a width of 0 or less:
// the width available) at the cursor, filled with `background`, mapping
// [x.min, x.max] to its width and [y.min, y.max] to its height, y upwards;
// what lies outside is clipped.  Returns the box, in window coordinates — to
// draw more into it, to place widgets against it, or to take its picture
// (App::capture).  An item of the given id covers it (ImGui::IsItemHovered()).
Rect plot(const char* id, std::span<const PlotLine> lines, Range x, Range y, ImVec2 size,
          const Vec3& background = {1.0, 1.0, 1.0});

// Wrapped help text behind a collapsing header.
void help(const char* text);

}  // namespace af::panels
