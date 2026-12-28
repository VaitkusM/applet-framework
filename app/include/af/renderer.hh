// Renderer: draws triangle meshes, line segments and points into a View.
//
// Geometry lives in small "buffers" classes that mirror CPU data on the GPU;
// the Renderer owns the shaders and per-view state.  Everything here needs a
// current GL context (available from App::setup() onwards).
#pragma once

#include <af/geom/mesh.hh>
#include <af/gpu.hh>
#include <af/style.hh>
#include <af/view.hh>

#include <span>

namespace af {

// GPU copy of a triangle mesh: positions, normals, an optional per-vertex
// scalar, triangles, and unique edges for wireframe display.
class MeshBuffers {
public:
  // Upload geometry.  `normals` must have one entry per mesh point.
  void set(const TriMesh& mesh, std::span<const Vec3> normals);
  // Upload only new positions and normals of a mesh with unchanged connectivity.
  void setPoints(std::span<const Vec3> points, std::span<const Vec3> normals);
  // Upload the scalar field shown by Shading::Field (one value per point), or
  // pass an empty span to remove it.
  void setScalars(std::span<const double> values);

  bool empty() const { return triangleIndices_ == 0; }

private:
  friend class Renderer;
  VertexArray vao_;
  Buffer positions_, normals_, scalars_, indices_;  // indices: [triangles | edges]
  GLsizei triangleIndices_ = 0, edgeIndices_ = 0;
  bool hasScalars_ = false;
};

// GPU copy of a set of line segments, drawn with a width in pixels.
class LineBuffers {
public:
  // `endpoints` holds two points per segment.
  void setSegments(std::span<const Vec3> endpoints);
  // A connected polyline through `points` (closed: last joins first).
  void setPolyline(std::span<const Vec3> points, bool closed = false);
  bool empty() const { return count_ == 0; }

private:
  friend class Renderer;
  VertexArray vao_;
  // The same segments as instances of the renderer's cylinder; set up by
  // Renderer::drawTubes on first use.
  mutable VertexArray tubeVao_;
  mutable bool tubeVaoReady_ = false;
  Buffer segments_;
  GLsizei count_ = 0;
};

// GPU copy of a set of points, drawn as round dots with a size in pixels.
class PointBuffers {
public:
  void set(std::span<const Vec3> points);
  bool empty() const { return count_ == 0; }

private:
  friend class Renderer;
  VertexArray vao_;
  // The same points as instances of the renderer's sphere; set up by
  // Renderer::drawSpheres on first use.
  mutable VertexArray sphereVao_;
  mutable bool sphereVaoReady_ = false;
  Buffer points_;
  GLsizei count_ = 0;
};

class Renderer {
public:
  Renderer();

  // Transparency needs two passes over a scene: everything opaque first,
  // then, blended over it and without writing depth, everything transparent.
  // While a pass is set, each draw call below looks at the opacity of what it
  // draws and does nothing if that belongs to the other pass; Pass::All (the
  // default) draws everything at once, in the order of the calls.
  enum class Pass { All, Opaque, Transparent };
  // `markerOpacity` applies to lines, points, tubes and spheres until the
  // next call; meshes take their opacity from the Style they are drawn with.
  void setPass(Pass pass, double markerOpacity = 1.0) {
    pass_ = pass;
    markerOpacity_ = float(markerOpacity);
  }

  // Direct all following draw calls to `view`.  `framebufferScale` is the
  // number of framebuffer pixels per logical pixel (2 on a typical HiDPI
  // display) and `framebufferHeight` the height of the window's framebuffer.
  // Sets the GL viewport and scissor box to the view's rectangle.
  void setView(const View& view, float framebufferScale, int framebufferHeight);
  // Clear colour and depth inside the current view.
  void clear(const Vec3& color);

  // Draw a mesh as described by `style`.  `fieldRange` maps the scalar field
  // to colours (Shading::Field), and `fieldCenter` is the value that
  // Colormap::Curvature has green; `model` places the mesh in the world.
  void drawMesh(const MeshBuffers& mesh, const Style& style, Range fieldRange = {},
                const Mat4& model = Mat4::Identity(), double fieldCenter = 0.0);
  // `depthBias` > 0 draws the primitives as if they were that fraction of
  // their distance closer to the viewer (0.001 = 0.1 %), so that lines and
  // points lying on a surface stay visible without showing through surfaces
  // that are clearly in front of them.
  void drawLines(const LineBuffers& lines, const Vec3& color, float widthPixels,
                 float depthBias = 0.0f);
  void drawPoints(const PointBuffers& points, const Vec3& color, float sizePixels,
                  float depthBias = 0.0f);
  // The same segments as lit cylinders `widthPixels` thick, and the same
  // points as lit spheres of diameter `sizePixels`: real geometry, sized on
  // screen like the flat versions.  It needs no depth bias: a cylinder lying
  // on a surface sticks out of it by half its thickness.
  void drawTubes(const LineBuffers& lines, const Vec3& color, float widthPixels);
  void drawSpheres(const PointBuffers& points, const Vec3& color, float sizePixels);
  // Lines or tubes, dots or spheres, as `style.solidMarkers` says.
  void drawLines(const LineBuffers& lines, const Vec3& color, float widthPixels, float depthBias,
                 const Style& style) {
    if (style.solidMarkers) drawTubes(lines, color, widthPixels);
    else drawLines(lines, color, widthPixels, depthBias);
  }
  void drawPoints(const PointBuffers& points, const Vec3& color, float sizePixels, float depthBias,
                  const Style& style) {
    if (style.solidMarkers) drawSpheres(points, color, sizePixels);
    else drawPoints(points, color, sizePixels, depthBias);
  }

  // A lit arrow from `from` to `to`; its shaft radius is 1/50 of its length.
  void drawArrow(const Vec3& from, const Vec3& to, const Vec3& color);

private:
  Shader meshShader_, lineShader_, pointShader_, tubeShader_, sphereShader_;
  // Unit shapes that drawTubes() / drawSpheres() instantiate: a cylinder as
  // (angle, end) pairs, and a sphere as unit vectors.
  Buffer tubeVertices_, sphereVertices_;
  GLsizei tubeVertexCount_ = 0, sphereVertexCount_ = 0;

  void setMarkerUniforms(const Shader& shader, const Vec3& color, float sizePixels) const;
  Texture environment_;        // sphere map of Shading::Environment
  MeshBuffers arrow_;          // unit arrow along +z, created on first use

  Mat4f view_ = Mat4f::Identity(), projection_ = Mat4f::Identity();
  Vec2f viewportPixels_{1.0f, 1.0f};  // size of the view in framebuffer pixels
  float scale_ = 1.0f;                 // framebuffer pixels per logical pixel
  float orthographicDistance_ = 0.0f;  // eye-to-target distance of an orthographic view, else 0

  Pass pass_ = Pass::All;
  float markerOpacity_ = 1.0f;

  float clipBias(float depthBias) const;
  // Prepare the GL state for drawing with `opacity` and set the shader's
  // uOpacity; false if the current pass does not draw it (nothing is changed
  // then).  Every successful begin() is followed by end().
  bool begin(const Shader& shader, float opacity) const;
  void end() const;
};

}  // namespace af
