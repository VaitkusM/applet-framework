// Scene: the objects an applet displays.
//
// An Object knows its bounds, how to draw itself, and optionally exposes
// scalar fields (for colour maps) and handles (points the user can drag).
// The stock objects cover triangle meshes, NURBS curves and surfaces,
// polylines and point sets; new kinds of content (volumes, splats, ...) are
// added by deriving from Object and implementing draw().
#pragma once

#include <af/geom/mesh.hh>
#include <af/geom/spline.hh>
#include <af/renderer.hh>

#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

namespace af {

// Everything an object needs to draw itself.
struct DrawContext {
  Renderer& renderer;
  const View& view;
  const Style& style;
  Range fieldRange;  // colour-map range of style.field over the whole scene
  // The value that Colormap::Curvature has green (Scene::fieldCenter).
  double fieldCenter = 0.0;
};

// What an object can say about a scalar field of its own.
struct FieldInfo {
  // The least value the field can have, if it has one: a measure of
  // distortion that is 0 (or 1) where there is none.  The automatic range of
  // such a field starts there (RangeMode::Robust), and Colormap::Curvature
  // runs from blue there over green in the middle of the range to red.
  // Nothing for a signed field like a curvature.
  std::optional<double> floor;
  // What the colour bar calls the field; empty: by its name.
  std::string label;
};

// In a scalar field: no value at this vertex.  Shading::Field draws the
// triangles around it grey, and the range of the field does not count it.
inline constexpr double kNoValue = std::numeric_limits<double>::quiet_NaN();

// Depth biases (see Renderer::drawLines) that keep flat lines visible on the
// surface they lie on, and flat points visible on those lines.
namespace look {
inline constexpr float kLineDepthBias = 1e-3f;
inline constexpr float kPointDepthBias = 2e-3f;
// A point set larger than this is drawn as flat dots even when the style asks
// for spheres: a sphere costs 80 triangles.
inline constexpr std::size_t kMaxSpheres = 20000;
}  // namespace look

class Object {
public:
  explicit Object(std::string name) : name(std::move(name)) {}
  virtual ~Object() = default;

  std::string name;
  bool visible = true;

  virtual Box3 bounds() const = 0;
  virtual void draw(const DrawContext& context) = 0;

  // Values of the named per-vertex scalar field, or an empty span if the
  // object has no such field.  Used to find the colour-map range of a scene.
  virtual std::span<const double> field(std::string_view /*name*/) const { return {}; }
  // The field as Shading::Field shows it with Style::smoothing passes: for
  // most objects the field itself.
  virtual std::span<const double> shownField(std::string_view name, int /*smoothing*/) const { return field(name); }
  // What the object says about the named field (nothing, for most).
  virtual FieldInfo fieldInfo(std::string_view /*name*/) const { return {}; }

  // Handles are points the user can pick and drag (mesh vertices, control
  // points).  Which ones are offered may depend on what `style` shows.
  virtual std::span<const Vec3> handles(const Style& /*style*/) const { return {}; }
  // Move handle `index` to `position` and update the object accordingly.
  virtual void moveHandle(std::size_t /*index*/, const Vec3& /*position*/) {}
  // The directions along which handle `index` is dragged by the arrows of
  // the HandleEditor: up to three unit vectors, one arrow each (red, green,
  // blue in this order).  The coordinate axes unless an object says
  // otherwise — a handle confined to a plane offers two directions in it.
  virtual std::vector<Vec3> handleAxes(std::size_t /*index*/) const {
    return {Vec3::UnitX(), Vec3::UnitY(), Vec3::UnitZ()};
  }

  // Changes with every change that affects the object's appearance, so that
  // caches (GPU buffers, value ranges) know when to refresh.  Revisions are
  // unique across all objects: no two states of any two objects share one.
  std::uint64_t revision() const { return revision_; }

protected:
  void touch() { revision_ = nextRevision(); }

private:
  static std::uint64_t nextRevision();
  std::uint64_t revision_ = nextRevision();
};

// A triangle mesh with per-vertex scalar fields.  The fields "mean" and
// "gauss" (discrete mean and Gauss curvature) are computed on demand; others
// are supplied with setField().
class MeshObject : public Object {
public:
  explicit MeshObject(std::string name, TriMesh mesh = {});

  const TriMesh& mesh() const { return mesh_; }
  const std::vector<Vec3>& normals() const { return normals_; }
  // Replace the mesh.  Normals are estimated from the mesh unless given.
  // All fields are dropped (they belong to the old vertices).
  void setMesh(TriMesh mesh, std::vector<Vec3> normals = {});
  // Move the vertices of the current mesh; connectivity and custom fields are
  // kept, curvatures are recomputed when next needed.
  void setPoints(std::vector<Vec3> points, std::vector<Vec3> normals = {});
  // Attach (or replace) a custom scalar field with one value per vertex
  // (kNoValue: none at that vertex), and what there is to say about it.
  void setField(std::string name, std::vector<double> values, FieldInfo info = {});
  FieldInfo fieldInfo(std::string_view name) const override;

  // When true, the vertices act as handles while the wireframe is shown.
  bool editableVertices = false;

  Box3 bounds() const override { return mesh_.bounds(); }
  void draw(const DrawContext& context) override;
  std::span<const double> field(std::string_view name) const override;
  // "mean" and "gauss" as computed from the mesh, after `smoothing` Laplace
  // passes among the vertices off the border; a vertex of the border, where
  // the estimates mean little, then has the mean of its neighbours off it.
  // A field set with setField() as it is.
  std::span<const double> shownField(std::string_view name, int smoothing) const override;
  // The normals that the reflection maps use with `smoothing` passes: those
  // estimated from the mesh smoothed (but for the border, which stays),
  // normals given with the mesh as they are.
  std::span<const Vec3> shownNormals(int smoothing) const;
  std::span<const Vec3> handles(const Style& style) const override;
  void moveHandle(std::size_t index, const Vec3& position) override;

private:
  TriMesh mesh_;
  std::vector<Vec3> normals_;
  bool normalsGiven_ = false;
  // Smoothed curvatures and normals, for the number of passes last asked for.
  mutable std::map<std::string, std::pair<int, std::vector<double>>, std::less<>> smoothedFields_;
  mutable std::pair<int, std::vector<Vec3>> smoothedNormals_{0, {}};
  int uploadedNormalSmoothing_ = 0;
  int uploadedFieldSmoothing_ = 0;
  std::map<std::string, std::vector<double>, std::less<>> fields_;      // custom fields
  std::map<std::string, FieldInfo, std::less<>> fieldInfo_;             // of the custom fields
  mutable std::map<std::string, std::vector<double>, std::less<>> derived_;  // cached curvatures

  // What the GPU buffers currently hold.
  MeshBuffers buffers_;
  enum class Upload { All, Points, None } pending_ = Upload::All;
  std::string uploadedField_;
  std::uint64_t uploadedFieldRevision_ = 0;
};

// A tensor-product NURBS surface (Bézier and B-spline surfaces included),
// shown as a tessellated mesh with its control net (in the style's net and
// point colours and sizes).  The control points are handles; moving one
// re-tessellates the surface.
class SurfaceObject : public MeshObject {
public:
  // `resolution` is the number of sample points per parametric direction.
  SurfaceObject(std::string name, NurbsSurface surface, int resolution = 50);

  const NurbsSurface& surface() const { return surface_; }
  void setSurface(NurbsSurface surface);

  Box3 bounds() const override;
  void draw(const DrawContext& context) override;
  std::span<const Vec3> handles(const Style& style) const override;
  void moveHandle(std::size_t index, const Vec3& position) override;

private:
  void tessellateSurface();

  NurbsSurface surface_;
  int resolution_;
  LineBuffers net_;
  PointBuffers points_;
  bool netDirty_ = true;
};

// A set of line segments or polylines of one colour.
class LinesObject : public Object {
public:
  explicit LinesObject(std::string name) : Object(std::move(name)) {}

  Vec3 color{0.1, 0.1, 0.1};
  float width = 2.0f;                      // in pixels, times Style::curveScale
  float depthBias = look::kLineDepthBias;  // of flat lines; see Renderer::drawLines

  void clear();
  // Append a polyline through `points` (closed: last joins first).
  void addPolyline(std::span<const Vec3> points, bool closed = false);
  // Append independent segments, two points each.
  void addSegments(std::span<const Vec3> endpoints);

  Box3 bounds() const override;
  void draw(const DrawContext& context) override;

private:
  std::vector<Vec3> endpoints_;  // two per segment
  LineBuffers buffers_;
  bool dirty_ = true;
};

// A NURBS curve with its control polygon.  The control points are handles.
class CurveObject : public LinesObject {
public:
  // `samples` is the number of points of the displayed polyline.
  CurveObject(std::string name, NurbsCurve curve, int samples = 200);

  const NurbsCurve& curve() const { return curve_; }

  Box3 bounds() const override;
  void draw(const DrawContext& context) override;
  std::span<const Vec3> handles(const Style& style) const override;
  void moveHandle(std::size_t index, const Vec3& position) override;

private:
  void sampleCurve();

  NurbsCurve curve_;
  int samples_;
  LineBuffers polygon_;
  PointBuffers points_;
  bool polygonDirty_ = true;
};

// A set of points drawn as round dots (point clouds, markers).
class PointsObject : public Object {
public:
  explicit PointsObject(std::string name, std::vector<Vec3> points = {});

  Vec3 color{0.9, 0.2, 0.2};
  float size = 6.0f;  // diameter in pixels
  float depthBias = look::kPointDepthBias;

  const std::vector<Vec3>& points() const { return points_; }
  void setPoints(std::vector<Vec3> points);

  Box3 bounds() const override;
  void draw(const DrawContext& context) override;

private:
  std::vector<Vec3> points_;
  PointBuffers buffers_;
  bool dirty_ = true;
};

// An ordered collection of objects.
class Scene {
public:
  std::vector<std::shared_ptr<Object>> objects;

  // Create an object in place and return it:
  //   auto mesh = scene.add<MeshObject>("bunny", std::move(triMesh));
  template <class T, class... Args>
  std::shared_ptr<T> add(Args&&... args) {
    auto object = std::make_shared<T>(std::forward<Args>(args)...);
    objects.push_back(object);
    return object;
  }
  // The first object with the given name, or null.
  std::shared_ptr<Object> find(std::string_view name) const;
  void remove(const Object& object);
  void clear() { objects.clear(); }

  // Bounds of all visible objects.
  Box3 bounds() const;
  // Colour-map range of `style.field` over all visible objects, chosen as
  // `style.rangeMode` asks.  Cached until an object or the request changes.
  Range fieldRange(const Style& style) const;
  // What the first visible object that has the field `name` says about it.
  FieldInfo fieldInfo(std::string_view name) const;
  // The value that Colormap::Curvature has green when `style.field` is shown
  // over `range`: 0, or the middle of the range for a field with a floor.
  double fieldCenter(const Style& style, Range range) const;

  // Draw all visible objects into `view`.  The renderer must already be
  // directed at the view (Renderer::setView).  If the style makes anything
  // transparent, the objects are drawn twice: Object::draw() is called once
  // for the opaque and once for the transparent pass (see Renderer::Pass).
  void draw(Renderer& renderer, const View& view, const Style& style) const;

private:
  struct RangeCache {
    std::string field;
    RangeMode mode{};
    double cutoff = 0;
    int smoothing = 0;
    std::uint64_t stamp = 0;  // fingerprint of the objects' revisions
    Range range;
  };
  mutable RangeCache rangeCache_;
};


}  // namespace af
