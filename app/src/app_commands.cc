// The script commands every applet understands.  docs/scripting.md documents
// them; the "help" command lists them at run time.
#include <af/app.hh>
#include <af/commands.hh>

#include <algorithm>
#include <cctype>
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
constexpr const char* kBandingNames[] = {"continuous", "quantized", "striped"};
constexpr const char* kBarPlaceNames[] = {"topLeft", "left", "bottomLeft", "topRight", "right", "bottomRight"};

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
  j["banding"] = kBandingNames[int(s.banding)];
  j["bands"] = s.bands;
  j["colorBar"] = s.colorBar;
  j["colorBarPlace"] = kBarPlaceNames[int(s.colorBarPlace)];
  j["smoothing"] = s.smoothing;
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
    } else if (key == "banding") {
      s.banding = parseEnum<Banding>(value, kBandingNames, "banding");
    } else if (key == "colorBar") {
      s.colorBar = value.get<bool>();
    } else if (key == "colorBarPlace") {
      s.colorBarPlace = parseEnum<BarPlace>(value, kBarPlaceNames, "colorBarPlace");
    } else if (key == "bands") {
      s.bands = value.get<int>();
      if (s.bands < limits::kMinBands || s.bands > limits::kMaxBands) throw Error("bands must be from 2 to 256");
    } else if (key == "smoothing") {
      s.smoothing = value.get<int>();
      if (s.smoothing < 0 || s.smoothing > limits::kMaxSmoothing) throw Error("smoothing must be from 0 to 50");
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

  query("help", R"(List the commands with their descriptions.
Arguments:
  filter: string, optional - only the commands with this text in their name
Returns: an object {command name: description}. A description is text laid out like this one: what the command does, then its Arguments, the Arrays it takes, what it Returns, and an Example of its arguments.
Example: {"filter": "mesh"})", [&c](const Json& args, const Arrays&) {
    // (Whatever the case of the letters.)
    const auto lower = [](std::string text) {
      for (char& ch : text) ch = char(std::tolower(static_cast<unsigned char>(ch)));
      return text;
    };
    const std::string filter = lower(args.value("filter", std::string()));
    Reply reply;
    reply.result = Json::object();
    for (const auto& [name, help] : c.list())
      if (lower(name).find(filter) != std::string::npos) reply.result[name] = help;
    return reply;
  });

  // --- scene -----------------------------------------------------------------------
  add("scene.clear", R"(Remove every object from the scene.)", [this](const Json&, const Arrays&) {
    scene.clear();
    return Reply{};
  });
  query("scene.list", R"(List the objects of the scene.
Returns: a list with one entry per object:
  name: string - what the object is called in the other commands
  visible: true or false
  min, max: [x, y, z] - two opposite corners of its bounding box (missing for an object with nothing in it))", [this](const Json&, const Arrays&) {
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
  add("object.remove", R"(Remove an object from the scene.
Arguments:
  name: string - the object (scene.list names them); an error if there is none
Example: {"name": "m"})", [this](const Json& args, const Arrays&) {
    scene.remove(*findObject<Object>(scene, args));
    return Reply{};
  });
  add("object.show", R"(Show or hide an object.
Arguments:
  name: string - the object
  visible: true or false, optional - default true
Example: {"name": "m", "visible": false})", [this](const Json& args, const Arrays&) {
    findObject<Object>(scene, args)->visible = args.value("visible", true);
    return Reply{};
  });
  query("object.handles", R"(Get the draggable points of an object. They are the control points of a control net or the vertices of a mesh, as offered with the current display options.
Arguments:
  name: string - the object
Returns arrays:
  points: N x 3 numbers - row k is handle k, the index that object.moveHandle takes
Example: {"name": "control points"})",
      [this](const Json& args, const Arrays&) {
        Reply reply;
        // (Of the style the scene is drawn with, as object.moveHandle counts them.)
        reply.arrays.addPoints("points", findObject<Object>(scene, args)->handles(sceneStyle()));
        return reply;
      });
  add("object.moveHandle", R"(Move one draggable point of an object. The applet reacts as to a drag with the mouse.
Arguments:
  name: string - the object
  index: integer - the handle, counted from 0 as in object.handles
  position: [x, y, z] - where it goes
Example: {"name": "control points", "index": 0, "position": [0, 0, 1]})",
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
  add("mesh.set", R"(Add a triangle mesh to the scene. An object of the same name is replaced.
Arguments:
  name: string - what to call it
Arrays:
  points: N x 3 numbers - the vertices
  triangles: M x 3 integers - for each triangle the rows of its three vertices in points, counted from 0, counter-clockwise seen from outside
Example: {"name": "m"} + points, triangles)",
      [this](const Json& args, const Arrays& arrays) {
        replaceObject<MeshObject>(scene, args, meshFromArrays(arrays));
        return Reply{};
      });
  query("mesh.get", R"(Get a mesh of the scene.
Arguments:
  name: string - the mesh
Returns arrays:
  points: N x 3 numbers - the vertices
  triangles: M x 3 integers - the vertices of each triangle, counted from 0
Example: {"name": "m"})",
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
  add("mesh.setPoints", R"(Move the vertices of a mesh; its triangles stay.
Arguments:
  name: string - the mesh
Arrays:
  points: N x 3 numbers - as many rows as the mesh has vertices
Example: {"name": "m"} + points)",
      [this](const Json& args, const Arrays& arrays) {
        findObject<MeshObject>(scene, args)->setPoints(arrays.points("points"));
        return Reply{};
      });
  add("mesh.setField", R"(Attach a number per vertex to a mesh, under a name. style.set shows it: {"shading": "field", "field": that name}.
Arguments:
  name: string - the mesh
  field: string - what to call the field
  floor: number, optional - the least value the field can have (0 for a measure of distortion, say): its automatic range then starts there, and the blue - green - red colours run from blue there
  label: string, optional - what the colour bar calls the field (default: its name)
Arrays:
  values: N numbers - one per vertex; NaN: no value at that vertex (the triangles around it are drawn grey)
Example: {"name": "m", "field": "height"} + values)",
      [this](const Json& args, const Arrays& arrays) {
        FieldInfo info;
        if (args.contains("floor")) {
          if (!args["floor"].is_number()) throw Error("floor must be a number");
          info.floor = args["floor"].get<double>();
        }
        if (args.contains("label")) info.label = args["label"].get<std::string>();
        findObject<MeshObject>(scene, args)->setField(args.at("field").get<std::string>(),
                                                     arrays.get<double>("values"), std::move(info));
        return Reply{};
      });
  query("mesh.getField", R"(Get a scalar field of a mesh.
Arguments:
  name: string - the mesh
  field: string - "mean" or "gauss" (the curvatures, which every mesh has) or a field attached with mesh.setField
  smoothing: integer from 0 to 50, optional - the field as it is shown with that many Laplace passes (see style.set; default 0: as it is)
Returns arrays:
  values: N numbers - one per vertex
Example: {"name": "m", "field": "mean"})",
      [this](const Json& args, const Arrays&) {
        const int smoothing = args.value("smoothing", 0);
        if (smoothing < 0 || smoothing > limits::kMaxSmoothing) throw Error("smoothing must be from 0 to 50");
        const auto values = findObject<MeshObject>(scene, args)->shownField(args.at("field").get<std::string>(), smoothing);
        if (values.empty()) throw Error("the mesh has no such field");
        Reply reply;
        reply.arrays.add<double>("values", values);
        return reply;
      });
  add("lines.set",
      R"(Add lines to the scene: one polyline, or separate segments. An object of the same name is replaced.
Arguments:
  name: string - what to call them
  color: [r, g, b], optional - each from 0 to 1
  width: number, optional - in pixels
  closed: true or false, optional - join the end of the polyline to its start (default false)
Arrays (one of the two):
  points: N x 3 numbers - the points of a polyline, in order
  segments: 2N x 3 numbers - N separate segments, two rows each
Example: {"name": "path", "color": [1, 0, 0], "width": 3} + points)",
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
  add("points.set", R"(Add points to the scene. An object of the same name is replaced.
Arguments:
  name: string - what to call them
  color: [r, g, b], optional - each from 0 to 1
  size: number, optional - their diameter in pixels
Arrays:
  points: N x 3 numbers
Example: {"name": "samples", "size": 8} + points)",
      [this](const Json& args, const Arrays& arrays) {
        // Read everything first: a bad request must not replace the object.
        const std::optional<Vec3> color = args.contains("color") ? std::optional(toVec3(args["color"])) : std::nullopt;
        const std::optional<float> size = args.contains("size") ? std::optional(args["size"].get<float>()) : std::nullopt;
        const auto points = replaceObject<PointsObject>(scene, args, arrays.points("points"));
        if (color) points->color = *color;
        if (size) points->size = *size;
        return Reply{};
      });
  add("file.load", R"(Hand a file to the applet, as if dropped onto it.
Arguments:
  name: string - the file name; its extension tells the format
Arrays:
  data: bytes - the contents of the file
Example: {"name": "model.obj"} + data)",
      [this](const Json& args, const Arrays& arrays) {
        const std::vector<std::uint8_t> bytes = arrays.get<std::uint8_t>("data");
        onFile({args.at("name").get<std::string>(), std::string(bytes.begin(), bytes.end())});
        return Reply{};
      });

  // --- appearance --------------------------------------------------------------------
  add("style.set", R"(Change display options. Only the options given change; an unknown option or a value out of range is an error, and then nothing changes.
Arguments (all optional):
  shading: "plain", "field", "slicing", "isophotes" or "environment"
  solid, wireframe, handles: true or false - filled triangles; triangle edges; control points and control nets
  color: [r, g, b] - the surface colour of plain shading
  field: string - the scalar field that shading "field" shows: "mean", "gauss" or one attached with mesh.setField
  colormap: "curvature" (blue - green - red, green at 0; of a field with a least value blue there and green in the middle of the range) or "viridis"
  rangeMode: "robust" (symmetric about 0, a fraction cutoff of extreme values ignored; of a field with a least value - see mesh.setField - from that value up, the same fraction of the largest values ignored), "minmax" or "manual"
  cutoff: number from 0 to 0.5 - for rangeMode "robust"
  range: [min, max] - for rangeMode "manual"; without it, a change to "manual" starts from the range in effect (the robust or the min - max one)
  isolines: integer, 0 or more - iso-lines across the range of the field
  banding: "continuous" (the colour map), "quantized" (`bands` colours of the map, each for an equal part of the range) or "striped" (white and blue in turn, `bands` pairs across the range and on beyond it) - how the colours follow the field; the last two are not shaded by the light
  bands: integer from 2 to 256 - for "quantized" and "striped" (default 8)
  colorBar: true or false - the colours of the field with their values to the right of them, as a bar in the main view
  colorBarPlace: "topLeft", "left", "bottomLeft", "topRight", "right" or "bottomRight" (the default) - where in the view the bar is
  smoothing: integer from 0 to 50 - Laplace passes over what is estimated from the triangles of a mesh: the fields "mean" and "gauss", and the normals of the shadings "isophotes" and "environment" (0: none; fields attached and normals given are shown as they are)
  slicingDirection: [x, y, z] - for shading "slicing"
  slicingScale: number, 0 or more - stripe pairs per unit length
  solidMarkers: true or false - control points as spheres and nets as cylinders, or flat dots and lines
  pointSize, netWidth: numbers - in pixels
  curveScale: number - factor on the width of curves
  pointColor, netColor: [r, g, b]
  surfaceOpacity, markerOpacity: numbers from 0 to 1
Example: {"shading": "field", "field": "mean", "wireframe": true})",
      [this](const Json& args, const Arrays&) {
        Style changed = style;  // all or nothing
        styleFromJson(args, changed);
        // A manual range that is not given starts from the one in effect.
        if (changed.rangeMode == RangeMode::Manual && style.rangeMode != RangeMode::Manual && !args.contains("range"))
          changed.range = scene.fieldRange(style);
        style = std::move(changed);
        return Reply{};
      });
  query("style.get", R"(Get the display options.
Returns: an object with every option of style.set and its current value.)", [this](const Json&, const Arrays&) {
    return Reply{styleToJson(style), {}};
  });
  add("camera.fit", R"(Frame the whole scene in the main view.)", [this](const Json&, const Arrays&) {
    fitView();
    return Reply{};
  });
  add("camera.set", R"(Place the camera of the main view. Only what is given changes.
Arguments (all optional):
  target: [x, y, z] - the point the camera looks at and turns about
  direction: [x, y, z] - the direction in which it looks
  up: [x, y, z] - what is up in the picture; counts only together with direction
  distance: number, above 0 - from the eye to the target
  orthographic: true or false - parallel projection instead of perspective
Example: {"direction": [0, 0, -1], "up": [0, 1, 0], "distance": 5})",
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
  query("camera.get", R"(Get the camera of the main view.
Returns:
  target, direction, up: [x, y, z]
  distance: number
  orthographic: true or false)", [this](const Json&, const Arrays&) {
    const Camera& camera = view.camera;
    Reply reply;
    reply.result["target"] = toJson(camera.target);
    reply.result["direction"] = toJson(camera.forward());
    reply.result["up"] = toJson(camera.up());
    reply.result["distance"] = camera.distance;
    reply.result["orthographic"] = camera.orthographic;
    return reply;
  });

  query("camera.project", R"(Find the pixel of a point of the scene in the main view.
Arguments:
  point: [x, y, z]
Returns:
  x, y: numbers - its pixel, in logical pixels from the top left corner of the page
  depth: number - from 0 to 1 if the point is in view
Example: {"point": [0, 0, 0]})",
      [this](const Json& args, const Arrays&) {
        const Vec3 p = view.project(toVec3(args.at("point")));
        Reply reply;
        reply.result["x"] = p.x();
        reply.result["y"] = p.y();
        reply.result["depth"] = p.z();
        return reply;
      });
  query("edit.selection", R"(Get the handle that is selected for dragging.
Returns: nothing if none is selected, else
  name: string - the object it belongs to
  index: integer - which of the object's handles, as in object.handles
  position: [x, y, z])",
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
  add("key", R"(Press a key, as on the keyboard (without modifier keys).
Arguments:
  key: string - the name of the key: "A" ... "Z", "0" ... "9", "LeftArrow", "Space", "Escape", "KeypadAdd", ... (the key names of Dear ImGui)
Example: {"key": "M"})",
      [this](const Json& args, const Arrays&) {
        const std::string name = args.at("key").get<std::string>();
        for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_NamedKey_END; ++key)
          if (name == ImGui::GetKeyName(ImGuiKey(key))) {
            onKey(ImGuiKey(key));
            return Reply{};
          }
        throw Error("unknown key '" + name + "'");
      });
  add("screenshot", R"(Draw the applet and get the picture.
Returns arrays:
  png: bytes - a PNG file)",
      [this](const Json&, const Arrays&) {
        const std::string png = screenshot();
        Reply reply;
        reply.arrays.add<std::uint8_t>("png", {reinterpret_cast<const std::uint8_t*>(png.data()), png.size()});
        return reply;
      });
  query("stats", R"(Get counters of the applet.
Returns:
  frames: integer - frames drawn since it started
  objects: integer - objects in the scene)", [this](const Json&, const Arrays&) {
    Reply reply;
    reply.result["frames"] = frameCount();
    reply.result["objects"] = scene.objects.size();
    return reply;
  });
}

}  // namespace af
