// Style: how surfaces are displayed.  One Style is passed to every draw call,
// so the same scene can be shown differently in different views.
#pragma once

#include <af/geom/types.hh>

#include <string>

namespace af {

// What determines the colour of a surface.
enum class Shading {
  Plain,        // uniform colour, lit
  Field,        // a per-vertex scalar field through a colour map, lit
  Slicing,      // stripes perpendicular to a direction (contour slices), unlit
  Isophotes,    // rings of equal reflection angle (4 degrees wide), unlit
  Environment,  // reflection of a sky photograph (sphere map), unlit
};

enum class Colormap {
  Curvature,  // diverging: blue (range.min) - green (0) - red (range.max)
  Viridis,    // sequential: dark purple (range.min) - yellow (range.max)
};

// How the value range of the displayed field is chosen.
enum class RangeMode {
  Robust,  // symmetric about 0, ignoring the `cutoff` fraction of extreme values
  MinMax,  // the exact minimum and maximum
  Manual,  // `range` as set by the user
};

struct Style {
  Shading shading = Shading::Plain;
  bool solid = true;        // filled triangles
  bool wireframe = false;   // triangle edges
  bool handles = true;      // control nets / control points of editable objects
  Vec3 color{1.0, 1.0, 1.0};  // Shading::Plain

  // Shading::Field
  std::string field = "mean";  // "mean", "gauss", or a field set with MeshObject::setField
  Colormap colormap = Colormap::Curvature;
  RangeMode rangeMode = RangeMode::Robust;
  double cutoff = 0.05;        // RangeMode::Robust: fraction of outliers ignored at each end
  Range range;                 // RangeMode::Manual (the other modes compute it per frame)
  int isolines = 0;            // number of iso-lines drawn across the range (0 = none)

  // Shading::Slicing
  Vec3 slicingDirection{0.0, 0.0, 1.0};  // unit normal of the slices
  double slicingScale = 1.0;             // white+green stripe pairs per world unit
};

}  // namespace af
