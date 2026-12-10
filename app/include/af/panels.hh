// Ready-made Dear ImGui panels for the framework's own types.  Each function
// emits widgets into the current window and returns true if the user changed
// something.
#pragma once

#include <af/scene.hh>

namespace af::panels {

// Shading mode, solid / wireframe / control net toggles, and the options of
// the selected mode (field, colour map and range; slicing direction and
// density).  `fields` lists the scalar fields offered for Shading::Field.
bool display(Style& style, std::span<const char* const> fields = {});

// How control structures and curves are drawn: as spheres and cylinders or
// as flat dots and lines, and their sizes (kept within af::limits).
bool markers(Style& style);

// markers(), plus the colours of the surface, the control points and the
// control net.
bool appearance(Style& style);

// A colour editor for a Vec3 with components in [0, 1].
bool color(const char* label, Vec3& value);

// The list of objects with visibility checkboxes.  Returns true on change.
bool objects(Scene& scene);

// Wrapped help text behind a collapsing header.
void help(const char* text);

}  // namespace af::panels
