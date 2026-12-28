#include <af/scene.hh>

#include <af/geom/curvature.hh>

#include <algorithm>
#include <cmath>

namespace af {

std::uint64_t Object::nextRevision() {
  static std::uint64_t counter = 0;  // the framework is single-threaded
  return ++counter;
}

// --- MeshObject -----------------------------------------------------------------

MeshObject::MeshObject(std::string name, TriMesh mesh) : Object(std::move(name)) {
  setMesh(std::move(mesh));
}

void MeshObject::setMesh(TriMesh mesh, std::vector<Vec3> normals) {
  mesh_ = std::move(mesh);
  normalsGiven_ = normals.size() == mesh_.points.size();
  normals_ = normalsGiven_ ? std::move(normals) : vertexNormals(mesh_);
  fields_.clear();
  fieldInfo_.clear();
  derived_.clear();
  smoothedFields_.clear();
  smoothedNormals_ = {0, {}};
  pending_ = Upload::All;
  touch();
}

void MeshObject::setPoints(std::vector<Vec3> points, std::vector<Vec3> normals) {
  if (points.size() != mesh_.points.size())
    throw Error("MeshObject::setPoints: the number of points must not change");
  mesh_.points = std::move(points);
  normalsGiven_ = normals.size() == mesh_.points.size();
  normals_ = normalsGiven_ ? std::move(normals) : vertexNormals(mesh_);
  derived_.clear();
  smoothedFields_.clear();
  smoothedNormals_ = {0, {}};
  if (pending_ == Upload::None) pending_ = Upload::Points;
  touch();
}

void MeshObject::setField(std::string name, std::vector<double> values, FieldInfo info) {
  if (values.size() != mesh_.points.size())
    throw Error("MeshObject::setField: one value per vertex is required");
  if (info.floor && !std::isfinite(*info.floor)) throw Error("MeshObject::setField: the least value of a field must be a number");
  fieldInfo_.insert_or_assign(name, std::move(info));
  fields_.insert_or_assign(std::move(name), std::move(values));
  touch();
}

FieldInfo MeshObject::fieldInfo(std::string_view name) const {
  if (const auto it = fieldInfo_.find(name); it != fieldInfo_.end() && fields_.find(name) != fields_.end()) return it->second;
  return {};
}

std::span<const double> MeshObject::field(std::string_view name) const {
  if (const auto it = fields_.find(name); it != fields_.end()) return it->second;
  if (name != "mean" && name != "gauss") return {};
  auto it = derived_.find(name);
  if (it == derived_.end())
    it = derived_.emplace(name, name == "mean" ? meanCurvature(mesh_) : gaussCurvature(mesh_)).first;
  return it->second;
}

std::span<const double> MeshObject::shownField(std::string_view name, int smoothing) const {
  // (A field that was attached stands in for the curvature of its name, and is not an estimate.)
  if (smoothing <= 0 || fields_.find(name) != fields_.end() || (name != "mean" && name != "gauss")) return field(name);
  auto it = smoothedFields_.find(name);
  if (it == smoothedFields_.end() || it->second.first != smoothing) {
    const std::span<const double> raw = field(name);
    // On the border of a mesh neither estimate means much (the Gauss curvature is 0 there):
    // it is not spread inwards, and a vertex of the border shows the mean of what its
    // neighbours off the border have.
    const std::vector<char> border = borderVertices(mesh_);
    std::vector<double> values = laplaceSmoothed(mesh_, raw, smoothing, border);
    std::vector<double> sum(values.size(), 0.0);
    std::vector<int> count(values.size(), 0);
    for (const auto& edge : uniqueEdges(mesh_))
      for (int k = 0; k < 2; ++k)
        if (border[edge[k]] && !border[edge[1 - k]]) {
          sum[edge[k]] += values[edge[1 - k]];
          ++count[edge[k]];
        }
    for (std::size_t v = 0; v < values.size(); ++v)
      if (count[v] > 0) values[v] = sum[v] / count[v];
    it = smoothedFields_.insert_or_assign(std::string(name), std::pair(smoothing, std::move(values))).first;
  }
  return it->second.second;
}

std::span<const Vec3> MeshObject::shownNormals(int smoothing) const {
  if (smoothing <= 0 || normalsGiven_) return normals_;
  if (smoothedNormals_.first != smoothing || smoothedNormals_.second.size() != normals_.size())
    smoothedNormals_ = {smoothing, laplaceSmoothedDirections(mesh_, normals_, smoothing)};
  return smoothedNormals_.second;
}

std::span<const Vec3> MeshObject::handles(const Style& style) const {
  if (editableVertices && style.wireframe) return mesh_.points;
  return {};
}

void MeshObject::moveHandle(std::size_t index, const Vec3& position) {
  if (index >= mesh_.points.size()) return;
  std::vector<Vec3> points = mesh_.points;
  points[index] = position;
  setPoints(std::move(points));
}

void MeshObject::draw(const DrawContext& context) {
  const Style& style = context.style;
  // (The reflection maps are the ones that show the noise of estimated normals.)
  const bool reflecting = style.shading == Shading::Isophotes || style.shading == Shading::Environment;
  const int normalSmoothing = reflecting && !normalsGiven_ ? std::clamp(style.smoothing, 0, limits::kMaxSmoothing) : 0;
  if (pending_ == Upload::All) {
    buffers_.set(mesh_, shownNormals(normalSmoothing));
    uploadedFieldRevision_ = 0;  // the new buffers hold no field yet
  } else if (pending_ == Upload::Points || normalSmoothing != uploadedNormalSmoothing_) {
    buffers_.setPoints(mesh_.points, shownNormals(normalSmoothing));
  }
  pending_ = Upload::None;
  uploadedNormalSmoothing_ = normalSmoothing;

  const int fieldSmoothing = std::clamp(style.smoothing, 0, limits::kMaxSmoothing);
  if (style.shading == Shading::Field &&
      (uploadedField_ != style.field || uploadedFieldRevision_ != revision() || uploadedFieldSmoothing_ != fieldSmoothing)) {
    buffers_.setScalars(shownField(style.field, fieldSmoothing));
    uploadedField_ = style.field;
    uploadedFieldRevision_ = revision();
    uploadedFieldSmoothing_ = fieldSmoothing;
  }
  context.renderer.drawMesh(buffers_, style, context.fieldRange, Mat4::Identity(), context.fieldCenter);
}

// --- SurfaceObject --------------------------------------------------------------

SurfaceObject::SurfaceObject(std::string name, NurbsSurface surface, int resolution)
    : MeshObject(std::move(name)), surface_(std::move(surface)), resolution_(resolution) {
  setMesh(tessellate(surface_, resolution_, resolution_));
}

void SurfaceObject::setSurface(NurbsSurface surface) {
  surface_ = std::move(surface);
  setMesh(tessellate(surface_, resolution_, resolution_));
  netDirty_ = true;
}

void SurfaceObject::tessellateSurface() {
  // Same sampling, hence same connectivity: only the positions change.
  setPoints(tessellate(surface_, resolution_, resolution_).points);
  netDirty_ = true;
}

Box3 SurfaceObject::bounds() const {
  Box3 box = MeshObject::bounds();
  for (const Vec3& p : surface_.points) box.extend(p);
  return box;
}

std::span<const Vec3> SurfaceObject::handles(const Style& style) const {
  if (style.handles) return surface_.points;
  return {};
}

void SurfaceObject::moveHandle(std::size_t index, const Vec3& position) {
  if (index >= surface_.points.size()) return;
  surface_.points[index] = position;
  tessellateSurface();
}

void SurfaceObject::draw(const DrawContext& context) {
  MeshObject::draw(context);
  if (!context.style.handles) return;
  if (netDirty_) {
    // One polyline per row and per column of the control grid.
    const int nu = surface_.basisU.count(), nv = surface_.basisV.count();
    std::vector<Vec3> endpoints;
    endpoints.reserve(std::size_t(4) * nu * nv);
    for (int i = 0; i < nu; ++i)
      for (int j = 0; j < nv; ++j) {
        if (j + 1 < nv) { endpoints.push_back(surface_.point(i, j)); endpoints.push_back(surface_.point(i, j + 1)); }
        if (i + 1 < nu) { endpoints.push_back(surface_.point(i, j)); endpoints.push_back(surface_.point(i + 1, j)); }
      }
    net_.setSegments(endpoints);
    points_.set(surface_.points);
    netDirty_ = false;
  }
  const Style& style = context.style;
  context.renderer.drawLines(net_, style.netColor, style.netWidth, look::kLineDepthBias, style);
  context.renderer.drawPoints(points_, style.pointColor, style.pointSize, look::kPointDepthBias, style);
}

// --- LinesObject ----------------------------------------------------------------

void LinesObject::clear() {
  endpoints_.clear();
  dirty_ = true;
  touch();
}

void LinesObject::addPolyline(std::span<const Vec3> points, bool closed) {
  for (std::size_t i = 0; i + 1 < points.size(); ++i) {
    endpoints_.push_back(points[i]);
    endpoints_.push_back(points[i + 1]);
  }
  if (closed && points.size() > 2) {
    endpoints_.push_back(points.back());
    endpoints_.push_back(points.front());
  }
  dirty_ = true;
  touch();
}

void LinesObject::addSegments(std::span<const Vec3> endpoints) {
  endpoints_.insert(endpoints_.end(), endpoints.begin(), endpoints.end() - endpoints.size() % 2);
  dirty_ = true;
  touch();
}

Box3 LinesObject::bounds() const {
  Box3 box;
  for (const Vec3& p : endpoints_) box.extend(p);
  return box;
}

void LinesObject::draw(const DrawContext& context) {
  if (dirty_) {
    buffers_.setSegments(endpoints_);
    dirty_ = false;
  }
  context.renderer.drawLines(buffers_, color, width * context.style.curveScale, depthBias, context.style);
}

// --- CurveObject ----------------------------------------------------------------

CurveObject::CurveObject(std::string name, NurbsCurve curve, int samples)
    : LinesObject(std::move(name)), curve_(std::move(curve)), samples_(samples) {
  sampleCurve();
}

void CurveObject::sampleCurve() {
  clear();
  addPolyline(curve_.sample(samples_));
  polygonDirty_ = true;
}

Box3 CurveObject::bounds() const {
  Box3 box = LinesObject::bounds();
  for (const Vec3& p : curve_.points) box.extend(p);
  return box;
}

std::span<const Vec3> CurveObject::handles(const Style& style) const {
  if (style.handles) return curve_.points;
  return {};
}

void CurveObject::moveHandle(std::size_t index, const Vec3& position) {
  if (index >= curve_.points.size()) return;
  curve_.points[index] = position;
  sampleCurve();
}

void CurveObject::draw(const DrawContext& context) {
  LinesObject::draw(context);
  if (!context.style.handles) return;
  if (polygonDirty_) {
    polygon_.setPolyline(curve_.points);
    points_.set(curve_.points);
    polygonDirty_ = false;
  }
  const Style& style = context.style;
  context.renderer.drawLines(polygon_, style.netColor, style.netWidth, look::kLineDepthBias, style);
  context.renderer.drawPoints(points_, style.pointColor, style.pointSize, look::kPointDepthBias, style);
}

// --- PointsObject ---------------------------------------------------------------

PointsObject::PointsObject(std::string name, std::vector<Vec3> points)
    : Object(std::move(name)), points_(std::move(points)) {}

void PointsObject::setPoints(std::vector<Vec3> points) {
  points_ = std::move(points);
  dirty_ = true;
  touch();
}

Box3 PointsObject::bounds() const {
  Box3 box;
  for (const Vec3& p : points_) box.extend(p);
  return box;
}

void PointsObject::draw(const DrawContext& context) {
  if (dirty_) {
    buffers_.set(points_);
    dirty_ = false;
  }
  if (context.style.solidMarkers && points_.size() <= look::kMaxSpheres)
    context.renderer.drawSpheres(buffers_, color, size);
  else
    context.renderer.drawPoints(buffers_, color, size, depthBias);
}

// --- Scene ----------------------------------------------------------------------

std::shared_ptr<Object> Scene::find(std::string_view name) const {
  for (const auto& object : objects)
    if (object->name == name) return object;
  return nullptr;
}

void Scene::remove(const Object& object) {
  std::erase_if(objects, [&](const auto& o) { return o.get() == &object; });
}

Box3 Scene::bounds() const {
  Box3 box;
  for (const auto& object : objects)
    if (object->visible) box.extend(object->bounds());
  return box;
}

Range Scene::fieldRange(const Style& style) const {
  if (style.rangeMode == RangeMode::Manual) return style.range;

  // Fingerprint of everything the range depends on besides the style: the
  // revisions of the visible objects (FNV-1a).  Revisions are unique across
  // objects, so a replaced object can never be mistaken for the old one.
  std::uint64_t stamp = 1469598103934665603ull;
  for (const auto& object : objects)
    if (object->visible) stamp = (stamp ^ object->revision()) * 1099511628211ull;
  RangeCache& c = rangeCache_;
  const int smoothing = std::clamp(style.smoothing, 0, limits::kMaxSmoothing);
  if (c.stamp == stamp && c.field == style.field && c.mode == style.rangeMode && c.cutoff == style.cutoff && c.smoothing == smoothing)
    return c.range;

  std::vector<double> values;
  for (const auto& object : objects) {
    if (!object->visible) continue;
    const auto f = object->shownField(style.field, smoothing);
    values.insert(values.end(), f.begin(), f.end());
  }
  Range range;
  if (style.rangeMode == RangeMode::Robust) {
    const std::optional<double> floor = fieldInfo(style.field).floor;
    range = floor ? floorRange(values, *floor, style.cutoff) : symmetricRange(values, style.cutoff);
  } else {
    bool any = false;
    for (double v : values) {
      if (!std::isfinite(v)) continue;
      range.min = any ? std::min(range.min, v) : v;
      range.max = any ? std::max(range.max, v) : v;
      any = true;
    }
  }
  c = {style.field, style.rangeMode, style.cutoff, smoothing, stamp, range};
  return range;
}

FieldInfo Scene::fieldInfo(std::string_view name) const {
  for (const auto& object : objects)
    if (object->visible && !object->field(name).empty()) return object->fieldInfo(name);
  return {};
}

double Scene::fieldCenter(const Style& style, Range range) const {
  return fieldInfo(style.field).floor ? (range.min + range.max) / 2 : 0.0;
}

void Scene::draw(Renderer& renderer, const View& view, const Style& style) const {
  const Range range = style.shading == Shading::Field ? fieldRange(style) : Range{};
  const DrawContext context{renderer, view, style, range,
                            style.shading == Shading::Field ? fieldCenter(style, range) : 0.0};
  const auto drawAll = [&] {
    for (const auto& object : objects)
      if (object->visible) object->draw(context);
  };
  if (style.surfaceOpacity >= 1.0 && style.markerOpacity >= 1.0) {
    renderer.setPass(Renderer::Pass::All);
    drawAll();
    return;
  }
  // Everything opaque first; then what is transparent, blended over it.  The
  // renderer skips in each pass what belongs to the other.
  renderer.setPass(Renderer::Pass::Opaque, style.markerOpacity);
  drawAll();
  renderer.setPass(Renderer::Pass::Transparent, style.markerOpacity);
  drawAll();
  renderer.setPass(Renderer::Pass::All);
}

}  // namespace af
