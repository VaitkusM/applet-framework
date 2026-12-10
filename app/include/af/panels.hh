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

// The list of objects with visibility checkboxes.  Returns true on change.
bool objects(Scene& scene);

// Wrapped help text behind a collapsing header.
void help(const char* text);

}  // namespace af::panels
