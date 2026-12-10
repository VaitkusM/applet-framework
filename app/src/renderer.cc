#include <af/renderer.hh>

#include "shaders.hh"

#include <cmath>
#include <vector>

// Embedded by af_embed_asset() in app/CMakeLists.txt.
extern "C" const unsigned char af_asset_environment_png[];
extern "C" const unsigned int af_asset_environment_png_size;

namespace af {
namespace {

// Vertex attribute slots shared by the mesh shader and MeshBuffers.
enum : GLuint { kPosition = 0, kNormal = 1, kScalar = 2 };

// GL works in single precision; geometry is kept in double on the CPU.
std::vector<float> toFloats(std::span<const Vec3> points) {
  std::vector<float> out(points.size() * 3);
  if (points.empty()) return out;
  Eigen::Map<Eigen::Matrix<float, 3, Eigen::Dynamic>>(out.data(), 3, Eigen::Index(points.size())) =
      Eigen::Map<const Eigen::Matrix<double, 3, Eigen::Dynamic>>(points.data()->data(), 3,
                                                                 Eigen::Index(points.size()))
          .cast<float>();
  return out;
}

Vec3f toFloat(const Vec3& v) { return v.cast<float>(); }

// A unit-length arrow along +z with the proportions of the reference viewer's
// axis arrows: shaft radius 1/50, a cone head over the last 15%.
TriMesh makeArrow() {
  constexpr int kSides = 12;
  constexpr double kRadius = 1.0 / 50.0, kHead = 0.15, kConeRadius = 3.9 * kRadius;
  constexpr double kShaftEnd = 1.0 - kHead / 3.9;  // the shaft ends inside the cone
  TriMesh mesh;
  const auto ring = [&](double radius, double z) {
    const Index first = Index(mesh.points.size());
    for (int i = 0; i < kSides; ++i) {
      const double a = 2.0 * 3.14159265358979323846 * i / kSides;
      mesh.points.emplace_back(radius * std::cos(a), radius * std::sin(a), z);
    }
    return first;
  };
  // Shaft: a tube between two rings.
  const Index bottom = ring(kRadius, 0.0), top = ring(kRadius, kShaftEnd);
  // Head: a cone from its own base ring (not shared, to keep the crease) to the tip.
  const Index base = ring(kConeRadius, 1.0 - kHead);
  const Index tip = Index(mesh.points.size());
  mesh.points.emplace_back(0.0, 0.0, 1.0);
  const Index baseCenter = Index(mesh.points.size());
  mesh.points.emplace_back(0.0, 0.0, 1.0 - kHead);
  for (Index i = 0; i < kSides; ++i) {
    const Index j = (i + 1) % kSides;
    mesh.triangles.push_back({bottom + i, bottom + j, top + i});
    mesh.triangles.push_back({bottom + j, top + j, top + i});
    mesh.triangles.push_back({base + i, base + j, tip});
    mesh.triangles.push_back({base + j, base + i, baseCenter});
  }
  return mesh;
}

// State every draw call relies on; Dear ImGui's renderer changes it each frame.
void setCommonState() {
  glEnable(GL_DEPTH_TEST);
  glDepthFunc(GL_LEQUAL);
  glDepthMask(GL_TRUE);
  glDisable(GL_CULL_FACE);
  glDisable(GL_BLEND);
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
}

}  // namespace

// --- MeshBuffers ---------------------------------------------------------------

void MeshBuffers::set(const TriMesh& mesh, std::span<const Vec3> normals) {
  vao_.bind();
  setPoints(mesh.points, normals);
  VertexArray::attribute(kPosition, positions_, 3);
  VertexArray::attribute(kNormal, normals_, 3);

  // Triangles and edges share one index buffer: [triangles | edges].
  const auto edges = uniqueEdges(mesh);
  std::vector<Index> indices;
  indices.reserve(mesh.triangles.size() * 3 + edges.size() * 2);
  for (const auto& t : mesh.triangles) indices.insert(indices.end(), t.begin(), t.end());
  for (const auto& e : edges) indices.insert(indices.end(), e.begin(), e.end());
  indices_.set<Index>(GL_ELEMENT_ARRAY_BUFFER, indices);
  triangleIndices_ = GLsizei(mesh.triangles.size() * 3);
  edgeIndices_ = GLsizei(edges.size() * 2);

  hasScalars_ = false;  // a field of the previous mesh no longer applies
  glBindVertexArray(0);
}

void MeshBuffers::setPoints(std::span<const Vec3> points, std::span<const Vec3> normals) {
  positions_.set<float>(GL_ARRAY_BUFFER, toFloats(points), GL_DYNAMIC_DRAW);
  normals_.set<float>(GL_ARRAY_BUFFER, toFloats(normals), GL_DYNAMIC_DRAW);
}

void MeshBuffers::setScalars(std::span<const double> values) {
  hasScalars_ = !values.empty();
  if (!hasScalars_) return;
  const std::vector<float> floats(values.begin(), values.end());
  scalars_.set<float>(GL_ARRAY_BUFFER, floats, GL_DYNAMIC_DRAW);
  vao_.bind();
  VertexArray::attribute(kScalar, scalars_, 1);
  glBindVertexArray(0);
}

// --- LineBuffers / PointBuffers -----------------------------------------------

void LineBuffers::setSegments(std::span<const Vec3> endpoints) {
  count_ = GLsizei(endpoints.size() / 2);
  segments_.set<float>(GL_ARRAY_BUFFER, toFloats(endpoints.first(std::size_t(count_) * 2)),
                       GL_DYNAMIC_DRAW);
  // Each instance reads its two endpoints from one interleaved record.
  vao_.bind();
  VertexArray::attribute(0, segments_, 3, 6 * sizeof(float), 0, 1);
  VertexArray::attribute(1, segments_, 3, 6 * sizeof(float), 3 * sizeof(float), 1);
  glBindVertexArray(0);
}

void LineBuffers::setPolyline(std::span<const Vec3> points, bool closed) {
  std::vector<Vec3> endpoints;
  if (points.size() >= 2) {
    endpoints.reserve(points.size() * 2);
    for (std::size_t i = 0; i + 1 < points.size(); ++i) {
      endpoints.push_back(points[i]);
      endpoints.push_back(points[i + 1]);
    }
    if (closed) {
      endpoints.push_back(points.back());
      endpoints.push_back(points.front());
    }
  }
  setSegments(endpoints);
}

void PointBuffers::set(std::span<const Vec3> points) {
  count_ = GLsizei(points.size());
  points_.set<float>(GL_ARRAY_BUFFER, toFloats(points), GL_DYNAMIC_DRAW);
  vao_.bind();
  VertexArray::attribute(0, points_, 3, 0, 0, 1);
  glBindVertexArray(0);
}

// --- Renderer -------------------------------------------------------------------

Renderer::Renderer()
    : meshShader_(shaders::kMeshVertex, shaders::kMeshFragment),
      lineShader_(shaders::kLineVertex, shaders::kLineFragment),
      pointShader_(shaders::kPointVertex, shaders::kPointFragment),
      // Loaded up front: a sampler must always have a complete texture bound.
      environment_(Texture::fromImage({af_asset_environment_png, af_asset_environment_png_size})) {}

void Renderer::setView(const View& view, float framebufferScale, int framebufferHeight) {
  view_ = view.camera.viewMatrix().cast<float>();
  projection_ = view.camera.projectionMatrix(view.aspect()).cast<float>();
  scale_ = framebufferScale;
  orthographicDistance_ = view.camera.orthographic ? float(view.camera.distance) : 0.0f;
  viewportPixels_ = {view.rect.w * scale_, view.rect.h * scale_};

  // GL's window origin is the bottom-left corner; View rectangles are top-left.
  const GLint x = GLint(std::lround(view.rect.x * scale_));
  const GLint y = framebufferHeight - GLint(std::lround((view.rect.y + view.rect.h) * scale_));
  const GLsizei w = GLsizei(std::lround(viewportPixels_.x()));
  const GLsizei h = GLsizei(std::lround(viewportPixels_.y()));
  glViewport(x, y, w, h);
  glEnable(GL_SCISSOR_TEST);
  glScissor(x, y, w, h);
}

void Renderer::clear(const Vec3& color) {
  setCommonState();
  glClearColor(float(color.x()), float(color.y()), float(color.z()), 1.0f);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

// The clip-space z offset that moves a point the fraction `depthBias` of its
// distance towards the viewer.  With eye-space depth d, a perspective
// projection has z_clip = A d + B and w = d; scaling d by (1 - bias) and
// renormalising to the old w gives z_clip + B bias / (1 - bias), the same for
// every point.  An orthographic projection has z_clip = -A z_eye + B and w = 1;
// there the shift is the fraction of the camera's distance to its target.
float Renderer::clipBias(float depthBias) const {
  if (orthographicDistance_ > 0) return projection_(2, 2) * depthBias * orthographicDistance_;
  return projection_(2, 3) * depthBias / (1.0f - depthBias);
}

void Renderer::drawMesh(const MeshBuffers& mesh, const Style& style, Range fieldRange,
                        const Mat4& model) {
  if (mesh.empty() || (!style.solid && !style.wireframe)) return;
  setCommonState();

  // A field that the mesh does not have falls back to plain shading.
  Shading shading = style.shading;
  if (shading == Shading::Field && !mesh.hasScalars_) shading = Shading::Plain;

  const Shader& s = meshShader_;
  s.use();
  s.set("uModel", Mat4f(model.cast<float>()));
  s.set("uView", view_);
  s.set("uProjection", projection_);
  s.set("uColor", toFloat(style.color));
  s.set("uColormap", int(style.colormap));
  s.set("uRange", Vec2f(float(fieldRange.min), float(fieldRange.max)));
  s.set("uIsoStep", style.isolines > 0
                        ? float((fieldRange.max - fieldRange.min) / (style.isolines + 1))
                        : 0.0f);
  s.set("uSliceDirection", toFloat(style.slicingDirection));
  s.set("uSliceScale", float(style.slicingScale));
  environment_.bind(0);
  s.set("uEnvironment", 0);

  glBindVertexArray(mesh.vao_.id());
  if (!mesh.hasScalars_) {
    glDisableVertexAttribArray(kScalar);  // read the constant below instead of a buffer
    glVertexAttrib1f(kScalar, 0.0f);
  }
  const auto edgeOffset = reinterpret_cast<const void*>(std::size_t(mesh.triangleIndices_) * sizeof(Index));

  if (style.solid) {
    s.set("uShading", int(shading));
    // Push the surface back a little so that edges and lines drawn on it win
    // the depth test.
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.0f, 1.0f);
    glDrawElements(GL_TRIANGLES, mesh.triangleIndices_, GL_UNSIGNED_INT, nullptr);
    glDisable(GL_POLYGON_OFFSET_FILL);
  }
  if (style.wireframe) {
    // Over a solid surface the edges are black; on their own they carry the
    // surface's colouring.
    s.set("uShading", style.solid ? 5 /* FLAT */ : int(shading));
    if (style.solid) s.set("uColor", Vec3f(0.0f, 0.0f, 0.0f));
    glDrawElements(GL_LINES, mesh.edgeIndices_, GL_UNSIGNED_INT, edgeOffset);
  }
  if (!mesh.hasScalars_) glEnableVertexAttribArray(kScalar);
  glBindVertexArray(0);
}

void Renderer::drawLines(const LineBuffers& lines, const Vec3& color, float widthPixels,
                         float depthBias) {
  if (lines.empty()) return;
  setCommonState();
  lineShader_.use();
  lineShader_.set("uViewProjection", Mat4f(projection_ * view_));
  lineShader_.set("uViewport", viewportPixels_);
  lineShader_.set("uWidth", widthPixels * scale_);
  lineShader_.set("uClipBias", clipBias(depthBias));
  lineShader_.set("uColor", toFloat(color));
  glBindVertexArray(lines.vao_.id());
  glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, lines.count_);
  glBindVertexArray(0);
}

void Renderer::drawPoints(const PointBuffers& points, const Vec3& color, float sizePixels,
                          float depthBias) {
  if (points.empty()) return;
  setCommonState();
  pointShader_.use();
  pointShader_.set("uViewProjection", Mat4f(projection_ * view_));
  pointShader_.set("uViewport", viewportPixels_);
  pointShader_.set("uSize", sizePixels * scale_);
  pointShader_.set("uClipBias", clipBias(depthBias));
  pointShader_.set("uColor", toFloat(color));
  glBindVertexArray(points.vao_.id());
  glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, points.count_);
  glBindVertexArray(0);
}

void Renderer::drawArrow(const Vec3& from, const Vec3& to, const Vec3& color) {
  if (arrow_.empty()) {
    const TriMesh mesh = makeArrow();
    arrow_.set(mesh, vertexNormals(mesh));
  }
  const Vec3 axis = to - from;
  const double length = axis.norm();
  if (length == 0) return;
  // Rotate +z onto the arrow's direction, scale to its length, move to `from`.
  Mat4 model = Mat4::Identity();
  model.topLeftCorner<3, 3>() =
      Eigen::Quaterniond::FromTwoVectors(Vec3::UnitZ(), axis).toRotationMatrix() * length;
  model.topRightCorner<3, 1>() = from;
  Style style;
  style.color = color;
  drawMesh(arrow_, style, {}, model);
}

}  // namespace af
