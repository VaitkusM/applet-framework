// The script commands every applet understands.  docs/scripting.md documents
// them; the "help" command lists them at run time.
#include <af/app.hh>
#include <af/commands.hh>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <optional>

namespace af {
namespace {

// --- small JSON helpers -----------------------------------------------------------

Json toJson(const Vec3& v) { return Json::array({v.x(), v.y(), v.z()}); }

Vec3 toVec3(const Json& j) {
  if (!j.is_array() || j.size() != 3) throw Error("expected an array of 3 numbers");
  return {j[0].get<double>(), j[1].get<double>(), j[2].get<double>()};
}

// Enum <-> name tables.
template <class E, std::size_t N>
E parseEnum(const Json& j, const char* const (&names)[N], const char* what) {
  const std::string name = j.get<std::string>();
  for (std::size_t i = 0; i < N; ++i)
    if (name == names[i]) return E(i);
  throw Error(std::string("unknown ") + what + " '" + name + "'");
}
constexpr const char* kShadingNames[] = {"plain", "field", "slicing", "isophotes", "environment"};
constexpr const char* kColormapNames[] = {"curvature", "viridis"};
constexpr const char* kRangeModeNames[] = {"robust", "minmax", "manual"};

Json styleToJson(const Style& s) {
  Json j;
  j["shading"] = kShadingNames[int(s.shading)];
  j["solid"] = s.solid;
  j["wireframe"] = s.wireframe;
  j["handles"] = s.handles;
  j["color"] = toJson(s.color);
  j["field"] = s.field;
  j["colormap"] = kColormapNames[int(s.colormap)];
  j["rangeMode"] = kRangeModeNames[int(s.rangeMode)];
  j["cutoff"] = s.cutoff;
  j["range"] = Json::array({s.range.min, s.range.max});
  j["isolines"] = s.isolines;
  j["slicingDirection"] = toJson(s.slicingDirection);
  j["slicingScale"] = s.slicingScale;
  j["solidMarkers"] = s.solidMarkers;
  j["pointSize"] = s.pointSize;
  j["netWidth"] = s.netWidth;
  j["curveScale"] = s.curveScale;
  j["pointColor"] = toJson(s.pointColor);
  j["netColor"] = toJson(s.netColor);
  j["surfaceOpacity"] = s.surfaceOpacity;
  j["markerOpacity"] = s.markerOpacity;
  return j;
}

// A number that is one.
double finite(const Json& value, const char* what) {
  const double number = value.get<double>();
  if (!std::isfinite(number)) throw Error(std::string(what) + " must be a finite number");
  return number;
}

// Apply the keys present in `j`; unknown keys are an error (they are typos),
// and so are values that the panels (panels.cc) would not let through.
void styleFromJson(const Json& j, Style& s) {
  for (const auto& [key, value] : j.items()) {
    if (key == "shading") s.shading = parseEnum<Shading>(value, kShadingNames, "shading");
    else if (key == "solid") s.solid = value.get<bool>();
    else if (key == "wireframe") s.wireframe = value.get<bool>();
    else if (key == "handles") s.handles = value.get<bool>();
    else if (key == "color") s.color = toVec3(value);
    else if (key == "field") s.field = value.get<std::string>();
    else if (key == "colormap") s.colormap = parseEnum<Colormap>(value, kColormapNames, "colormap");
    else if (key == "rangeMode") s.rangeMode = parseEnum<RangeMode>(value, kRangeModeNames, "range mode");
    else if (key == "cutoff") {
      s.cutoff = finite(value, "cutoff");
      if (s.cutoff < 0 || s.cutoff > 0.5) throw Error("cutoff must be between 0 and 0.5");
    } else if (key == "range") {
      const double a = finite(value.at(0), "range"), b = finite(value.at(1), "range");
      if (a > b) throw Error("range must be [min, max] with min <= max");
      s.range = {a, b};
    } else if (key == "isolines") {
      s.isolines = value.get<int>();
      if (s.isolines < 0) throw Error("isolines must not be negative");
    } else if (key == "slicingDirection") {
      const Vec3 direction = toVec3(value);
      if (!direction.allFinite() || direction.norm() == 0) throw Error("slicingDirection must be a direction");
      s.slicingDirection = direction.normalized();
    } else if (key == "slicingScale") {
      s.slicingScale = finite(value, "slicingScale");
      if (s.slicingScale < 0) throw Error("slicingScale must not be negative");
    }
    else if (key == "solidMarkers") s.solidMarkers = value.get<bool>();
    else if (key == "pointSize") s.pointSize = std::clamp(value.get<float>(), limits::kMinPointSize, limits::kMaxPointSize);
    else if (key == "netWidth") s.netWidth = std::clamp(value.get<float>(), limits::kMinLineWidth, limits::kMaxLineWidth);
    else if (key == "curveScale") s.curveScale = std::clamp(value.get<float>(), limits::kMinCurveScale, limits::kMaxCurveScale);
    else if (key == "pointColor") s.pointColor = toVec3(value);
    else if (key == "netColor") s.netColor = toVec3(value);
    else if (key == "surfaceOpacity") s.surfaceOpacity = std::clamp(value.get<double>(), 0.0, 1.0);
    else if (key == "markerOpacity") s.markerOpacity = std::clamp(value.get<double>(), 0.0, 1.0);
    else throw Error("unknown style option '" + key + "'");
  }
}

// The object called args["name"], of type T.
template <class T>
std::shared_ptr<T> findObject(const Scene& scene, const Json& args) {
  const std::string name = args.at("name").get<std::string>();
  const auto object = std::dynamic_pointer_cast<T>(scene.find(name));
  if (!object) throw Error("no such object: '" + name + "'");
  return object;
}

// Create the object called args["name"], replacing one that exists.
template <class T, class... Args>
std::shared_ptr<T> replaceObject(Scene& scene, const Json& args, Args&&... rest) {
  const std::string name = args.at("name").get<std::string>();
  if (const auto old = scene.find(name)) scene.remove(*old);
  return scene.add<T>(name, std::forward<Args>(rest)...);
}

TriMesh meshFromArrays(const Arrays& arrays) {
  TriMesh mesh;
  mesh.points = arrays.points("points");
  arrays.requireColumns("triangles", 3);
  const std::vector<Index> flat = arrays.get<Index>("triangles");
  mesh.triangles.resize(flat.size() / 3);
  std::memcpy(static_cast<void*>(mesh.triangles.data()), flat.data(), flat.size() * sizeof(Index));
  for (Index i : flat)
    if (i >= mesh.points.size()) throw Error("triangle index out of range");
  return mesh;
}

}  // namespace

void App::registerCommands() {
  CommandRegistry& c = commands();
  // Commands that change what is shown are wrapped so that a frame follows;
  // queries are not, so that polling an idle applet leaves it idle.
  const auto add = [&](const char* name, const char* help, Command command) {
    c.add(name, help, [this, command = std::move(command)](const Json& args, const Arrays& arrays) {
      // A frame follows a failure as well: the command may have got as far
      // as changing something.
      try {
        Reply reply = command(args, arrays);
        requestRedraw();
        return reply;
      } catch (...) {
        requestRedraw();
        throw;
      }
    });
  };
  const auto query = [&](const char* name, const char* help, Command command) {
    c.add(name, help, std::move(command));
  };

  query("help", "List all commands: {name: description}.", [&c](const Json&, const Arrays&) {
    Reply reply;
    reply.result = Json::object();
    for (const auto& [name, help] : c.list()) reply.result[name] = help;
    return reply;
  });

  // --- scene -----------------------------------------------------------------------
  add("scene.clear", "Remove all objects.", [this](const Json&, const Arrays&) {
    scene.clear();
    return Reply{};
  });
  query("scene.list", "List objects: [{name, visible, min, max}].", [this](const Json&, const Arrays&) {
    Reply reply;
    reply.result = Json::array();
    for (const auto& object : scene.objects) {
      const Box3 box = object->bounds();
      Json entry;
      entry["name"] = object->name;
      entry["visible"] = object->visible;
      if (!box.empty()) {
        entry["min"] = toJson(box.min);
        entry["max"] = toJson(box.max);
      }
      reply.result.push_back(std::move(entry));
    }
    return reply;
  });
  add("object.remove", "Remove object {name}.", [this](const Json& args, const Arrays&) {
    scene.remove(*findObject<Object>(scene, args));
    return Reply{};
  });
  add("object.show", "Show or hide object {name, visible}.", [this](const Json& args, const Arrays&) {
    findObject<Object>(scene, args)->visible = args.value("visible", true);
    return Reply{};
  });
  query("object.handles", "Get the draggable points of object {name} as currently offered; returns array points (N x 3).",
      [this](const Json& args, const Arrays&) {
        Reply reply;
        // (Of the style the scene is drawn with, as object.moveHandle counts them.)
        reply.arrays.addPoints("points", findObject<Object>(scene, args)->handles(sceneStyle()));
        return reply;
      });
  add("object.moveHandle", "Move handle {index} of object {name} to {position}.",
      [this](const Json& args, const Arrays&) {
        const auto object = findObject<Object>(scene, args);
        const std::size_t index = args.at("index").get<std::size_t>();
        const Vec3 position = toVec3(args.at("position"));
        if (index >= object->handles(sceneStyle()).size()) throw Error("the object has no such handle");
        object->moveHandle(index, position);
        onEdit(*object, index);
        return Reply{};
      });

  // --- content ---------------------------------------------------------------------
  add("mesh.set", "Add or replace mesh {name}; arrays: points (N x 3), triangles (M x 3).",
      [this](const Json& args, const Arrays& arrays) {
        replaceObject<MeshObject>(scene, args, meshFromArrays(arrays));
        return Reply{};
      });
  query("mesh.get", "Get mesh {name}; returns arrays points, triangles.",
      [this](const Json& args, const Arrays&) {
        const TriMesh& mesh = findObject<MeshObject>(scene, args)->mesh();
        Reply reply;
        reply.arrays.addPoints("points", mesh.points);
        reply.arrays.add<Index>("triangles",
                                {mesh.triangles.empty() ? nullptr : mesh.triangles.data()->data(),
                                 mesh.triangles.size() * 3},
                                {mesh.triangles.size(), 3});
        return reply;
      });
  add("mesh.setPoints", "Move the vertices of mesh {name}; array: points (N x 3).",
      [this](const Json& args, const Arrays& arrays) {
        findObject<MeshObject>(scene, args)->setPoints(arrays.points("points"));
        return Reply{};
      });
  add("mesh.setField", "Attach scalar field {field} to mesh {name}; array: values (N).",
      [this](const Json& args, const Arrays& arrays) {
        findObject<MeshObject>(scene, args)->setField(args.at("field").get<std::string>(),
                                                     arrays.get<double>("values"));
        return Reply{};
      });
  query("mesh.getField", "Get scalar field {field} of mesh {name} (\"mean\", \"gauss\" or custom); returns array values.",
      [this](const Json& args, const Arrays&) {
        const auto values = findObject<MeshObject>(scene, args)->field(args.at("field").get<std::string>());
        if (values.empty()) throw Error("the mesh has no such field");
        Reply reply;
        reply.arrays.add<double>("values", values);
        return reply;
      });
  add("lines.set",
      "Add or replace lines {name, color?, width?, closed?}; array: points (N x 3, a polyline) or segments (2N x 3).",
      [this](const Json& args, const Arrays& arrays) {
        // Read everything first: a bad request must not replace the object.
        const bool segments = arrays.has("segments");
        const std::vector<Vec3> points = arrays.points(segments ? "segments" : "points");
        const std::optional<Vec3> color = args.contains("color") ? std::optional(toVec3(args["color"])) : std::nullopt;
        const std::optional<float> width =
            args.contains("width") ? std::optional(args["width"].get<float>()) : std::nullopt;
        const bool closed = args.value("closed", false);
        const auto lines = replaceObject<LinesObject>(scene, args);
        if (color) lines->color = *color;
        if (width) lines->width = *width;
        if (segments) lines->addSegments(points);
        else lines->addPolyline(points, closed);
        return Reply{};
      });
  add("points.set", "Add or replace points {name, color?, size?}; array: points (N x 3).",
      [this](const Json& args, const Arrays& arrays) {
        // Read everything first: a bad request must not replace the object.
        const std::optional<Vec3> color = args.contains("color") ? std::optional(toVec3(args["color"])) : std::nullopt;
        const std::optional<float> size = args.contains("size") ? std::optional(args["size"].get<float>()) : std::nullopt;
        const auto points = replaceObject<PointsObject>(scene, args, arrays.points("points"));
        if (color) points->color = *color;
        if (size) points->size = *size;
        return Reply{};
      });
  add("file.load", "Load a file as if it had been dropped: {name}; array: data (bytes).",
      [this](const Json& args, const Arrays& arrays) {
        const std::vector<std::uint8_t> bytes = arrays.get<std::uint8_t>("data");
        onFile({args.at("name").get<std::string>(), std::string(bytes.begin(), bytes.end())});
        return Reply{};
      });

  // --- appearance --------------------------------------------------------------------
  add("style.set", "Set display options, e.g. {shading: \"field\", field: \"mean\", wireframe: true}.",
      [this](const Json& args, const Arrays&) {
        Style changed = style;  // all or nothing
        styleFromJson(args, changed);
        style = std::move(changed);
        return Reply{};
      });
  query("style.get", "Get all display options.", [this](const Json&, const Arrays&) {
    return Reply{styleToJson(style), {}};
  });
  add("camera.fit", "Frame the whole scene.", [this](const Json&, const Arrays&) {
    fitView();
    return Reply{};
  });
  add("camera.set", "Set any of {target, direction, up (with direction), distance, orthographic}.",
      [this](const Json& args, const Arrays&) {
        Camera camera = view.camera;  // all or nothing
        for (const auto& [key, value] : args.items())
          if (key != "target" && key != "direction" && key != "up" && key != "distance" && key != "orthographic")
            throw Error("unknown camera option '" + key + "'");
        if (args.contains("target")) camera.target = toVec3(args["target"]);
        if (args.contains("direction")) {
          const Vec3 direction = toVec3(args["direction"]);
          if (direction.norm() == 0) throw Error("the direction must not be zero");
          camera.lookAlong(direction, args.contains("up") ? toVec3(args["up"]) : camera.up());
        }
        if (args.contains("distance")) {
          camera.distance = args["distance"].get<double>();
          if (!(camera.distance > 0)) throw Error("the distance must be positive");
        }
        if (args.contains("orthographic")) camera.orthographic = args["orthographic"].get<bool>();
        view.camera = camera;
        return Reply{};
      });
  query("camera.get", "Get {target, direction, up, distance, orthographic}.", [this](const Json&, const Arrays&) {
    const Camera& camera = view.camera;
    Reply reply;
    reply.result["target"] = toJson(camera.target);
    reply.result["direction"] = toJson(camera.forward());
    reply.result["up"] = toJson(camera.up());
    reply.result["distance"] = camera.distance;
    reply.result["orthographic"] = camera.orthographic;
    return reply;
  });

  query("camera.project", "Map world {point} to the pixel {x, y, depth} of the main view (depth in [0, 1] if visible).",
      [this](const Json& args, const Arrays&) {
        const Vec3 p = view.project(toVec3(args.at("point")));
        Reply reply;
        reply.result["x"] = p.x();
        reply.result["y"] = p.y();
        reply.result["depth"] = p.z();
        return reply;
      });
  query("edit.selection", "Get the handle selected for dragging: {name, index, position}, or null.",
        [this](const Json&, const Arrays&) {
          Reply reply;
          const auto object = editor.selectedObject();
          const auto position = editor.selectedPosition(sceneStyle());
          if (object && position) {
            reply.result["name"] = object->name;
            reply.result["index"] = editor.selectedHandle();
            reply.result["position"] = toJson(*position);
          }
          return reply;
        });

  // --- introspection and testing ------------------------------------------------------
  add("key", "Press a key as on the keyboard: {key: \"M\"} (Dear ImGui key names).",
      [this](const Json& args, const Arrays&) {
        const std::string name = args.at("key").get<std::string>();
        for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_NamedKey_END; ++key)
          if (name == ImGui::GetKeyName(ImGuiKey(key))) {
            onKey(ImGuiKey(key));
            return Reply{};
          }
        throw Error("unknown key '" + name + "'");
      });
  add("screenshot", "Render a frame; returns array png (the encoded image).",
      [this](const Json&, const Arrays&) {
        const std::string png = screenshot();
        Reply reply;
        reply.arrays.add<std::uint8_t>("png", {reinterpret_cast<const std::uint8_t*>(png.data()), png.size()});
        return reply;
      });
  query("stats", "Get {frames, objects}.", [this](const Json&, const Arrays&) {
    Reply reply;
    reply.result["frames"] = frameCount();
    reply.result["objects"] = scene.objects.size();
    return reply;
  });
}

}  // namespace af
