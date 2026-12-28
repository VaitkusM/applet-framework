// GLSL sources of the framework's three shader programs.
//
// They are written in GLSL ES 3.00 without a #version line; af::Shader adds
// the right preamble for WebGL2 or desktop OpenGL 3.3.
#pragma once

namespace af::shaders {

// --- Surfaces -----------------------------------------------------------------

inline constexpr char kMeshVertex[] = R"glsl(
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in float aScalar;

uniform mat4 uModel;       // object -> world
uniform mat4 uView;        // world -> eye
uniform mat4 uProjection;  // eye -> clip

out vec3 vWorld;   // world-space position
out vec3 vEye;     // eye-space position
out vec3 vNormal;  // eye-space normal (not normalised)
out float vScalar;
out float vNoValue;  // above 0: a vertex of the triangle has no value of the field

void main() {
  vec4 world = uModel * vec4(aPosition, 1.0);
  vec4 eye = uView * world;
  vWorld = world.xyz;
  vEye = eye.xyz;
  vNormal = mat3(uView * uModel) * aNormal;  // rigid motion + uniform scale only
  // (af::kNoValue arrives as 1e30: see MeshBuffers::setScalars.)
  bool none = aScalar > 1e29;
  vScalar = none ? 0.0 : aScalar;
  vNoValue = none ? 1.0 : 0.0;
  gl_Position = uProjection * eye;
}
)glsl";

inline constexpr char kMeshFragment[] = R"glsl(
in vec3 vWorld;
in vec3 vEye;
in vec3 vNormal;
in float vScalar;
in float vNoValue;

// Values of af::Shading, plus FLAT for unlit single-colour drawing.
const int PLAIN = 0, FIELD = 1, SLICING = 2, ISOPHOTES = 3, ENVIRONMENT = 4, FLAT = 5;
// Values of af::Colormap.
const int CURVATURE = 0, VIRIDIS = 1;
// Values of af::Banding.
const int CONTINUOUS = 0, QUANTIZED = 1, STRIPED = 2;

uniform int uShading;
uniform vec3 uColor;            // PLAIN, FLAT
uniform int uColormap;          // FIELD
uniform vec2 uRange;            // FIELD: (min, max) of the colour map
uniform float uCenter;          // FIELD, CURVATURE: the value that is green
uniform float uIsoStep;         // FIELD: scalar distance between iso-lines, 0 = none
uniform int uBanding;           // FIELD
uniform float uBands;           // FIELD, QUANTIZED and STRIPED: af::Style::bands (2 or more)
uniform vec3 uSliceDirection;   // SLICING
uniform float uSliceScale;      // SLICING: stripe pairs per world unit
uniform sampler2D uEnvironment; // ENVIRONMENT
uniform float uOpacity;         // 1 = opaque

out vec4 fragColor;

// Coverage (0..1) of a periodic band: `d` is the signed distance, in units of
// the period, from the fragment to the nearest band edge (positive inside the
// band).  Dividing by the screen-space footprint antialiases the edge and
// fades distant, sub-pixel stripes to their average.
float band(float d, float footprint) {
  return clamp(d / max(footprint, 1e-6) + 0.5, 0.0, 1.0);
}

// Fully saturated colour of a hue in [0, 240] degrees (red - green - blue).
vec3 hue(float h) {
  float x = 1.0 - abs(mod(h / 60.0, 2.0) - 1.0);
  if (h <= 60.0) return vec3(1.0, x, 0.0);
  if (h <= 120.0) return vec3(x, 1.0, 0.0);
  if (h <= 180.0) return vec3(0.0, 1.0, x);
  return vec3(0.0, x, 1.0);
}

// Diverging map of the reference viewer: green at the centre (0 for a
// curvature), red at max, blue at min.  As af::curvatureColor.
vec3 curvatureColor(float value) {
  float d = value - uCenter;
  if (d == 0.0) return hue(120.0);  // also for the range {0, 0} of a field that vanishes everywhere
  if (d < 0.0) {
    float end = uRange.x - uCenter;
    float a = end != 0.0 ? clamp(d / end, 0.0, 1.0) : 1.0;
    return hue(120.0 + 120.0 * a);
  }
  float end = uRange.y - uCenter;
  float a = end != 0.0 ? clamp(d / end, 0.0, 1.0) : 1.0;
  return hue(120.0 * (1.0 - a));
}

// Polynomial fit of matplotlib's "viridis" (by Matt Zucker, public domain).
vec3 viridis(float t) {
  const vec3 c0 = vec3(0.2777273272234177, 0.005407344544966578, 0.3340998053353061);
  const vec3 c1 = vec3(0.1050930431085774, 1.404613529898575, 1.384590162594685);
  const vec3 c2 = vec3(-0.3308618287255563, 0.214847559468213, 0.09509516302823659);
  const vec3 c3 = vec3(-4.634230498983486, -5.799100973351585, -19.33244095627987);
  const vec3 c4 = vec3(6.228269936347081, 14.17993336680509, 56.69055260068105);
  const vec3 c5 = vec3(4.776384997670288, -13.74514537774601, -65.35303263337234);
  const vec3 c6 = vec3(-5.435455855934631, 4.645852612178535, 26.3124352495832);
  return c0 + t * (c1 + t * (c2 + t * (c3 + t * (c4 + t * (c5 + t * c6)))));
}

// The colour that the colour map has for a value of the field.
vec3 mapColor(float value) {
  float span = uRange.y - uRange.x;
  return uColormap == CURVATURE
             ? curvatureColor(value)
             : viridis(span != 0.0 ? clamp((value - uRange.x) / span, 0.0, 1.0) : 0.0);
}

// QUANTIZED: colour `i` of the uBands colours, i = 0 .. uBands - 1 (clamped):
// that of the colour map at i / (uBands - 1) of the range.
vec3 bandColor(float i) {
  float last = uBands - 1.0;
  return mapColor(uRange.x + (uRange.y - uRange.x) * clamp(i, 0.0, last) / last);
}

// Two-sided headlight shading: some ambient light plus a directional light
// shining along the view axis.
vec3 lit(vec3 base) {
  vec3 n = normalize(vNormal);
  if (!gl_FrontFacing) n = -n;
  return base * (0.2 + 0.8 * max(n.z, 0.0));
}

// Reflection of the eye-to-fragment vector, as used by OpenGL sphere mapping.
// It does not depend on the sign of the normal.
vec3 reflection() {
  return reflect(normalize(vEye), normalize(vNormal));
}

void main() {
  vec3 color;
  if (uShading == PLAIN) {
    color = lit(uColor);
  } else if (uShading == FIELD && vNoValue > 0.0) {
    // A triangle with a vertex that has no value: grey, lit.
    color = lit(vec3(0.55));
  } else if (uShading == FIELD) {
    float span = uRange.y - uRange.x;
    if (uBanding == CONTINUOUS || !(span > 0.0)) {
      color = lit(mapColor(vScalar));
    } else {
      // In steps, and unlit: the colours are to be told apart.  g counts the
      // steps from the lower end of the range.
      float g = (vScalar - uRange.x) / span * uBands;
      if (uBanding == QUANTIZED) {
        // Step i is for g in [i, i + 1); within half a pixel of an end of it
        // the colour of the neighbour comes in.
        float i = floor(g);
        float inside = g - i, footprint = max(fwidth(g), 1e-6);
        color = mix(mix(bandColor(i), bandColor(i - 1.0), clamp(0.5 - inside / footprint, 0.0, 1.0)),
                    bandColor(i + 1.0), clamp(0.5 - (1.0 - inside) / footprint, 0.0, 1.0));
      } else {
        // White for the first half of each step, blue for the second.
        float blue = band(0.25 - abs(fract(g) - 0.75), fwidth(g));
        color = mix(vec3(1.0), vec3(0.0, 0.0, 1.0), blue);
      }
    }
    if (uIsoStep > 0.0) {
      // Dark lines where the field crosses multiples of the step.
      float g = (vScalar - uRange.x) / uIsoStep;
      float distancePixels = abs(fract(g - 0.5) - 0.5) / max(fwidth(g), 1e-6);
      color = mix(color, vec3(0.0), 0.85 * (1.0 - smoothstep(0.5, 1.5, distancePixels)));
    }
  } else if (uShading == SLICING) {
    // White for the first half of each period, green for the second.
    float t = dot(vWorld, uSliceDirection) * uSliceScale;
    float green = band(0.25 - abs(fract(t) - 0.75), fwidth(t));
    color = mix(vec3(1.0), vec3(0.0, 1.0, 0.0), green);
  } else if (uShading == ISOPHOTES) {
    // Rings of constant angle between the reflected ray and the view axis,
    // alternating red and white every 4 degrees.
    float t = degrees(acos(clamp(reflection().z, -1.0, 1.0))) / 8.0;
    float red = band(0.25 - abs(fract(t) - 0.25), fwidth(t));
    color = mix(vec3(1.0), vec3(1.0, 0.0, 0.0), red);
  } else if (uShading == ENVIRONMENT) {
    // OpenGL sphere-map texture coordinates.
    vec3 r = reflection();
    float m = 2.0 * sqrt(r.x * r.x + r.y * r.y + (r.z + 1.0) * (r.z + 1.0));
    color = texture(uEnvironment, r.xy / max(m, 1e-6) + 0.5).rgb;
  } else {
    color = uColor;
  }
  fragColor = vec4(color, uOpacity);
}
)glsl";

// --- Lines ----------------------------------------------------------------------
// One instance per segment, expanded to a screen-space quad of constant pixel
// width (WebGL has no wide lines).

inline constexpr char kLineVertex[] = R"glsl(
layout(location = 0) in vec3 aStart;  // per instance
layout(location = 1) in vec3 aEnd;    // per instance

uniform mat4 uViewProjection;
uniform vec2 uViewport;    // size of the view in framebuffer pixels
uniform float uWidth;      // line width in framebuffer pixels
uniform float uClipBias;   // added to clip-space z (see Renderer::clipBias)

void main() {
  vec4 a = uViewProjection * vec4(aStart, 1.0);
  vec4 b = uViewProjection * vec4(aEnd, 1.0);

  // Clip the segment against the near plane (z = -w) before the perspective
  // division, which is meaningless for points behind the eye.
  float da = a.z + a.w, db = b.z + b.w;
  if (da < 0.0 && db < 0.0) {
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);  // entirely behind: outside the clip volume
    return;
  }
  if (da < 0.0) a = mix(a, b, da / (da - db));
  if (db < 0.0) b = mix(b, a, db / (db - da));

  // gl_VertexID 0..3 enumerates the quad's corners: bit 0 picks the endpoint,
  // bit 1 the side.
  float end = float(gl_VertexID & 1);
  float side = float(gl_VertexID >> 1) * 2.0 - 1.0;

  vec2 direction = (b.xy / b.w - a.xy / a.w) * uViewport;  // in pixels
  float length2 = dot(direction, direction);
  direction = length2 > 0.0 ? direction * inversesqrt(length2) : vec2(1.0, 0.0);
  vec2 normal = vec2(-direction.y, direction.x);

  vec4 p = mix(a, b, end);
  p.xy += normal * side * uWidth / uViewport * p.w;
  p.z += uClipBias;
  gl_Position = p;
}
)glsl";

inline constexpr char kLineFragment[] = R"glsl(
uniform vec3 uColor;
uniform float uOpacity;
out vec4 fragColor;
void main() { fragColor = vec4(uColor, uOpacity); }
)glsl";

// --- Points ---------------------------------------------------------------------
// One instance per point, expanded to a screen-space quad and cut to a disc.

inline constexpr char kPointVertex[] = R"glsl(
layout(location = 0) in vec3 aCenter;  // per instance

uniform mat4 uViewProjection;
uniform vec2 uViewport;    // size of the view in framebuffer pixels
uniform float uSize;       // diameter in framebuffer pixels
uniform float uClipBias;   // added to clip-space z (see Renderer::clipBias)

out vec2 vCorner;  // (-1..1, -1..1) across the quad

void main() {
  vCorner = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1)) * 2.0 - 1.0;
  vec4 p = uViewProjection * vec4(aCenter, 1.0);
  p.xy += vCorner * uSize / uViewport * p.w;
  p.z += uClipBias;
  gl_Position = p;
}
)glsl";

inline constexpr char kPointFragment[] = R"glsl(
in vec2 vCorner;
uniform vec3 uColor;
uniform float uOpacity;
out vec4 fragColor;
void main() {
  if (dot(vCorner, vCorner) > 1.0) discard;
  fragColor = vec4(uColor, uOpacity);
}
)glsl";

// --- Solid markers --------------------------------------------------------------
// Lines as cylinders and points as spheres: one instance of a small unit
// shape per segment / point, built in eye space with a radius that covers a
// given number of pixels at the marker's depth.  Being real geometry they are
// lit, and hide and are hidden correctly.

// World (= eye space) length that one framebuffer pixel covers at eye-space
// position p.  The clip-space w is the depth under a perspective projection
// and 1 under an orthographic one, which makes one formula serve both.
#define AF_PIXEL_LENGTH \
  "float pixelLength(vec3 p) {\n" \
  "  return abs((uProjection * vec4(p, 1.0)).w) * 2.0 / (uViewport.y * uProjection[1][1]);\n" \
  "}\n"

inline constexpr char kTubeVertex[] =
    R"glsl(
layout(location = 0) in vec3 aShape;  // (angle around the axis, end: 0 or 1, part: see below)
layout(location = 1) in vec3 aStart;  // per instance
layout(location = 2) in vec3 aEnd;    // per instance

uniform mat4 uView;
uniform mat4 uProjection;
uniform vec2 uViewport;  // size of the view in framebuffer pixels
uniform float uSize;     // diameter in framebuffer pixels

out vec3 vNormal;  // eye space
)glsl" AF_PIXEL_LENGTH R"glsl(
// aShape.z: 1 = on the wall of the cylinder, 2 = rim of an end cap,
// 0 = centre of an end cap.
void main() {
  vec3 a = (uView * vec4(aStart, 1.0)).xyz;
  vec3 b = (uView * vec4(aEnd, 1.0)).xyz;
  vec3 axis = b - a;
  float len = length(axis);
  vec3 t = len > 0.0 ? axis / len : vec3(0.0, 0.0, 1.0);
  // Any frame around the axis will do.
  vec3 u = normalize(cross(t, abs(t.z) < 0.9 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0)));
  vec3 v = cross(t, u);

  vec3 center = mix(a, b, aShape.y);
  vec3 radial = cos(aShape.x) * u + sin(aShape.x) * v;
  float radius = aShape.z > 0.5 ? 0.5 * uSize * pixelLength(center) : 0.0;
  vNormal = aShape.z == 1.0 ? radial : (aShape.y > 0.5 ? t : -t);
  gl_Position = uProjection * vec4(center + radius * radial, 1.0);
}
)glsl";

inline constexpr char kSphereVertex[] =
    R"glsl(
layout(location = 0) in vec3 aUnit;    // point of the unit sphere
layout(location = 1) in vec3 aCenter;  // per instance

uniform mat4 uView;
uniform mat4 uProjection;
uniform vec2 uViewport;  // size of the view in framebuffer pixels
uniform float uSize;     // diameter in framebuffer pixels

out vec3 vNormal;  // eye space
)glsl" AF_PIXEL_LENGTH R"glsl(
void main() {
  vec3 center = (uView * vec4(aCenter, 1.0)).xyz;
  vNormal = aUnit;  // the sphere need not turn with the camera
  gl_Position = uProjection * vec4(center + 0.5 * uSize * pixelLength(center) * aUnit, 1.0);
}
)glsl";

// Shared by tubes and spheres: the headlight shading of the surfaces.
inline constexpr char kMarkerFragment[] = R"glsl(
in vec3 vNormal;
uniform vec3 uColor;
uniform float uOpacity;
out vec4 fragColor;
void main() {
  vec3 n = normalize(vNormal);
  fragColor = vec4(uColor * (0.2 + 0.8 * max(n.z, 0.0)), uOpacity);
}
)glsl";

#undef AF_PIXEL_LENGTH

}  // namespace af::shaders
