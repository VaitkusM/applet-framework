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
  // 1 = opaque, 0 = invisible.  Transparent things are drawn after all
  // opaque ones and do not hide each other.
  double surfaceOpacity = 1.0;  // surfaces (solid and wireframe)
  double markerOpacity = 1.0;   // control points, control nets, curves, points

  // Shading::Field
  std::string field = "mean";  // "mean", "gauss", or a field set with MeshObject::setField
  Colormap colormap = Colormap::Curvature;
  RangeMode rangeMode = RangeMode::Robust;
  double cutoff = 0.05;        // RangeMode::Robust: fraction of outliers ignored at each end
  Range range;                 // RangeMode::Manual (the other modes compute it per frame)
  int isolines = 0;            // number of iso-lines drawn across the range (0 = none)

  // Laplace smoothing, as a number of passes (0: none; af::laplaceSmoothed),
  // of what is estimated from the triangles of a mesh and shows their noise:
  // the fields "mean" and "gauss" of Shading::Field, and the normals that
  // Shading::Isophotes and Shading::Environment reflect in.  Fields attached
  // to a mesh and normals given with it are shown as they are.
  int smoothing = 0;

  // Shading::Slicing
  Vec3 slicingDirection{0.0, 0.0, 1.0};  // unit normal of the slices
  double slicingScale = 1.0;             // white+green stripe pairs per world unit

  // Control structures and curves.  Sizes are in pixels and do not change
  // with the zoom.
  bool solidMarkers = true;    // points as lit spheres, lines as lit cylinders (false: flat dots and lines)
  float pointSize = 9.0f;      // diameter of control points
  float netWidth = 3.0f;       // width of control net edges
  float curveScale = 1.0f;     // factor on the width of curves and other lines (LinesObject::width)
  Vec3 pointColor{1.0, 0.0, 1.0};  // control points (objects with colours of their own ignore it)
  Vec3 netColor{0.3, 0.3, 1.0};    // control net edges
};

// Limits the interface keeps the sizes above within.
namespace limits {
inline constexpr float kMinPointSize = 2.0f, kMaxPointSize = 30.0f;
inline constexpr float kMinLineWidth = 1.0f, kMaxLineWidth = 15.0f;
inline constexpr float kMinCurveScale = 0.25f, kMaxCurveScale = 5.0f;
inline constexpr int kMaxSmoothing = 50;  // Style::smoothing
}  // namespace limits

}  // namespace af
