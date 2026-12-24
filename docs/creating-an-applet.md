# Creating an applet

An applet is its own small repository that contains the framework as a git
submodule. [applet-simple3d](https://github.com/VaitkusM/applet-simple3d) is a
complete example in one source file; this page walks through the same steps.

## 1. Set up the repository

```sh
mkdir my-applet && cd my-applet && git init -b main
git submodule add https://github.com/VaitkusM/applet-framework extern/applet-framework
cp extern/applet-framework/CMakePresets.json .
mkdir src data
```

`CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.24)
project(my-applet LANGUAGES C CXX)

set(AF_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(AF_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory(extern/applet-framework)

af_add_applet(my-applet
  TITLE "My applet"          # page title
  SOURCES src/main.cc
  DATA data)                 # optional: files shipped with the applet
```

`af_add_applet` creates the program for the desktop presets and a complete
static site in `build/web/dist/my-applet/` for the browser presets. It owns
all Emscripten settings; an applet never needs linker flags of its own.
Further options: `LIBS <targets>` links additional libraries, `FILES <files>`
copies extra static files next to `index.html`.

## 2. Write the applet

`src/main.cc`:

```cpp
#include <af/af.hh>

class MyApplet : public af::App {
  // Once, when the window and the graphics context exist.
  void setup() override {
    // onFile() throws for a file it cannot show; no hook but onFile itself
    // may let that out, so setup() reports it instead.
    try {
      if (auto file = af::platform::readData(AF_DATA_DIR, "model.obj")) onFile(*file);
    } catch (const af::Error& error) {
      status(error.what());
    }
  }

  // Every frame: the user interface, written with Dear ImGui.
  void gui() override {
    if (!beginSidebar("My applet")) return;
    af::panels::display(style);          // the standard display options
    if (ImGui::Button("Fit")) fitView();
    endSidebar();
  }

  // A file was dropped onto the applet (or named in the URL / on the command
  // line).  readMesh() throws on a bad file; the framework shows the message.
  void onFile(af::File file) override {
    af::TriMesh mesh = af::readMesh(file.data, af::formatOf(file.name));  // before touching the scene
    scene.clear();
    scene.add<af::MeshObject>(file.name, std::move(mesh));
    fitView();
  }

  void onKey(ImGuiKey key) override {
    if (key == ImGuiKey_W) style.wireframe = !style.wireframe;
  }
};

AF_MAIN(MyApplet)
```

What the base class gives you:

| Member | Purpose |
|---|---|
| `scene` | the objects that are drawn: `scene.add<af::MeshObject>(name, mesh)` etc. |
| `view` | the main view and its camera (`view.camera.lookAlong(...)`, `fitView()`) |
| `style` | how things are shown: shading mode, wireframe, field, colour map; size, colour and look (spheres and cylinders, or flat) of control points, nets and curves |
| `editor` | picking and dragging of handles (mesh vertices, control points) |
| `beginSidebar()` / `endSidebar()` | a panel docked to the left for the controls |
| `viewWidget(view, background, draw)` | a second view inside any ImGui window |
| `status(message)` | a short message at the bottom of the view |
| `capture(done)`, `capture(done, region)` | a picture of the window, or of a rectangle of it, delivered as PNG when the frame is complete |
| `view.flat`, `editor.direct` | a 2D applet: a view of a plane (the mouse pans and zooms at the pointer, and never turns the camera) whose handles are dragged directly, like the points of a drawing — see [2D applets](#2d-applets) |
| `af::panels::plot(...)` | a plot of functions (polylines over a range) in the sidebar; it returns its rectangle, to draw markers into or to take its picture |
| `af::decodeImage(bytes)`, `af::encodePng(image)` (`af/image.hh`) | pictures: a PNG, JPEG, BMP, GIF or TGA file as RGBA pixels (`af::Image`; a photo taken with the camera on its side comes out upright), and pixels as a PNG file |
| `af::platform::openFile(accept, done)`, `openFiles(accept, each)` | a file dialog (in the browser; `hasFileDialog()` tells) for one file, or for several at once |
| `af::platform::decodeVideo(file, request, frame, done, failed)` | frames of a video as `af::Image`s, a given number spread evenly over the video or a part of it, scaled down to a given size; they arrive one by one while the applet runs. The browser's own decoder in the browser, `ffmpeg` on the desktop (`hasVideoDecoder()` tells whether there is one) |
| `af::Texture` (`af/gpu.hh`) | pixels on the GPU, for a shader of your own or for `ImGui::Image(ImTextureID(texture.id()), size)`; `update()` replaces them (the frames of a video, a picture being computed), `Filter::Nearest` shows them as squares |
| `requestRedraw()` | needed only when you change something outside the hooks |
| `af::tr(text)`, `af::trId(text)`, `af::addTranslations(language, table)` (`af/i18n.hh`) | an interface in several languages: texts are written in English and looked up in a table for the language chosen — see [Interface languages](#interface-languages) |
| `config.font` | the font of the interface: `Font::Compact` (the default, of fixed pitch) or `Font::Text` (proportional, with ő, ű, Greek and mathematical symbols) |
| `af::platform::remember(key, data)`, `recall(key)`, `forget(key)` | a few small pieces of data that outlive the session (a list of recent files, say): the page's `localStorage` in the browser, a configuration folder on the desktop; they fail quietly where there is no storage |
| `af::RecentFiles` (`af/recent.hh`) | the list behind a *File > Recent* menu: the last files opened (twenty at most), with their contents, kept between sessions with `remember()`; `remove(index)` takes one off |

Hooks: `setup()`, `gui()`, `draw(renderer)` for custom drawing, `onKey(key)`,
`onFile(file)`, `onEdit(object, handle)` after the user dragged a handle, and
`sceneStyle()` if the scene is to be drawn with another style than `style`.

### Scene objects

| Class | Content | Handles the user can drag |
|---|---|---|
| `af::MeshObject` | triangle mesh, per-vertex scalar fields (`setField`), built-in fields `"mean"` and `"gauss"` | vertices (if `editableVertices`, while the wireframe is shown) |
| `af::SurfaceObject` | NURBS / Bézier surface with its control net | control points |
| `af::CurveObject` | NURBS curve with its control polygon | control points |
| `af::LinesObject` | line segments and polylines | – |
| `af::PointsObject` | points | – |

Your own kind of content derives from `af::Object` and implements `bounds()`
and `draw()`; see `PointsObject` in the framework's `app/src/scene.cc` for the
smallest complete example. To let the user drag points of it, also implement
`handles()` (where they are) and `moveHandle()` (what moving one does), and
`handleAxes()` if a point is to be dragged along other directions than the
coordinate axes — two directions, say, for a point confined to a plane. The
selection is kept by the number of the handle: an object that changes which
handles it offers while one may be selected tells the editor that one's new
number (`editor.renumber(index)`), or clears the selection (`editor.clear()`).

### 2D applets

A drawing in a plane needs three settings, made once in `setup()`:

```cpp
view.flat = true;                                    // pan and zoom only
view.camera.orthographic = true;
view.camera.lookAlong({0, 0, -1}, {0, 1, 0});        // the xy plane, y up
editor.direct = true;                                // press a handle and drag it
style.solidMarkers = false;                          // flat dots and lines
```

Everything else is as in 3D: objects with `z = 0`, handles, `onEdit()`.
Things that lie on each other are ordered by their depth bias
(`LinesObject::depthBias`, `PointsObject::depthBias`, `Renderer::drawLines`):
the larger, the nearer to the viewer. An object that is edited in the plane
should keep `z = 0` in its `moveHandle()`.
[applet-curves](https://github.com/VaitkusM/applet-curves) is a complete
example, with a switch to 3D and back.

### Interface languages

The texts of an interface are written in English and wrapped in `af::tr()`;
a table per language gives the translations, with the English text as the
key. A text that has no translation is shown as it is, so English needs no
table and a translation can grow bit by bit:

```cpp
static constexpr std::pair<const char*, const char*> kHungarian[] = {
    {"My applet", "Az én appletem"},
    {"Degree", "Fokszám"},
    {"Fit", "Teljes nézet"},
    {"Drag a control point.", "Húzzon el egy kontrollpontot."},
};

MyApplet() { config.font = Config::Font::Text; }   // see below

void setup() override { af::addTranslations("hu", kHungarian); }

void gui() override {
  if (!beginSidebar(af::trId("My applet"))) return;
  ImGui::SliderInt(af::trId("Degree"), &degree_, 1, 9);
  if (ImGui::Button(af::trId("Fit"))) fitView();
  ImGui::TextWrapped("%s", af::tr("Drag a control point."));
  af::panels::display(style);          // the framework's panels translate themselves
  endSidebar();
}
```

- **`af::trId()` for labels, `af::tr()` for everything else.** Dear ImGui
  tells widgets and windows apart by their labels. `trId("Degree")` gives
  `"Fokszám###Degree"`: the translation is shown, and the English text after
  `###` is the identity, so a window stays where it was and a header stays
  open when the language changes. Use `tr()` for text that is only shown:
  `Text`, tooltips, the items of a combo box, status messages.
- **The language** is `en` at start-up, or the start-up option `lang`
  (`?lang=hu` in the browser, `--lang=hu` on the desktop), which is read
  before `setup()`. `af::setLanguage(code)` changes it at any time — from a
  menu built over `af::languages()`, say — and scripts do the same with the
  command `language.set`. A language nobody has added a table for shows the
  English texts.
- **The framework's own texts** — the panels of `af/panels.hh`, the messages
  of `App` — come in English and Hungarian. `addTranslations()` for a
  language that has a table adds to it, and replaces the wording of a text
  that is there already.
- **Letters.** Texts are UTF-8. The compact font has the letters of Western
  European languages only (Basic Latin and Latin-1). A letter it lacks — the
  Hungarian ő and ű, Greek, arrows, mathematical operators — is taken from a
  second, proportional font (DejaVu Sans), so nothing shows as `?`, but the
  mixture is a makeshift: an applet whose language needs such letters sets
  `config.font = Config::Font::Text` in its constructor, and the whole
  interface is set in that font. (`config.font` is read when the window is
  made, before `setup()`.) What the font covers is listed in
  [app/assets/README.md](../app/assets/README.md).
- Messages of errors (`af::Error`) and of the script commands stay English.

### Pictures and videos

[examples/media](../examples/media/main.cc) is a complete applet around
these: files dropped onto it, or chosen in a dialog, become textures.

```cpp
void onFile(af::File file) override {
  if (af::formatOf(file.name) != "mp4") {
    af::Image image = af::decodeImage(file.data);          // throws af::Error: shown as a status message
    texture_ = af::Texture(image.width, image.height, image.rgba.data());
    return;
  }
  af::VideoRequest request;
  request.frames = 20;       // from the middles of 20 equal parts of the video
  request.maxSize = 256;     // the longer side, in pixels
  af::platform::decodeVideo(file, request,
      [this](af::VideoFrame frame) { frames_.push_back(std::move(frame.image)); },   // one at a time
      [this](int frames, double seconds) { status(std::to_string(frames) + " frames"); },
      [this](std::string error) { status(error); });
}
```

- An `af::Image` is RGBA, 8 bits a channel, rows from the top. Photos come
  out upright: the orientation a phone records in a JPEG is applied.
- A video is decoded by what is there: the browser's `<video>` element in
  the browser — so the formats are the browser's, MP4 / H.264 and WebM
  everywhere — and the programs `ffmpeg` and `ffprobe` on the desktop, if
  they are installed (`af::platform::hasVideoDecoder()`; not on Windows).
  Either way the frames arrive one per frame of the applet, which goes on
  drawing and can show them as they come.
- `ImGui::Image(ImTextureID(texture.id()), size)` shows a texture in the
  interface; `texture.update(width, height, rgba)` replaces its pixels.

### Numerics

`af_geom` (`#include <af/geom/geom.hh>`) contains meshes, mesh file formats,
normals, discrete curvature, iso-lines, ray picking and NURBS evaluation, all on
[Eigen](https://eigen.tuxfamily.org) types (`af::Vec3` is `Eigen::Vector3d`).
Eigen itself — dense and sparse linear algebra, decompositions, solvers — is
available to every applet (`#include <Eigen/Sparse>` etc.) and is compiled
with SIMD in the browser. Larger C or C++ libraries can be added as CMake
targets and passed to `af_add_applet(... LIBS ...)`; link them to the
`af_abi_flags` interface target so that they are compiled with the same
exception and SIMD settings (`af_flags` adds the framework's C++20 language
level on top).

### Making the applet scriptable

Every applet understands the [built-in commands](scripting.md). To add your
own, register it in `setup()`:

```cpp
af::commands().add("knot.set", R"(Set the type of the knot.
Arguments:
  p, q: integers, 1 to 7 - the windings around the axis and around the tube
Example: {"p": 2, "q": 3})",
    [this](const af::Json& args, const af::Arrays&) {
      setKnot(args.at("p"), args.at("q"));
      requestRedraw();
      return af::Reply{};
    });
```

It is then callable from JavaScript, Python and Julia without further work,
and its description is what `help` shows there — see
[Scripting](scripting.md#adding-commands-to-an-applet) for its layout.

## 3. Build and run

```sh
cmake --preset native && cmake --build --preset native && ./build/native/my-applet

source extern/applet-framework/tools/env.sh      # after tools/setup-emsdk.sh, once
cmake --preset web && cmake --build --preset web
python3 -m http.server -d build/web/dist/my-applet
```

Builds are incremental. To make builds from scratch quick as well (a fresh
build directory, a changed option), compile through
[ccache](https://ccache.dev): `export CMAKE_C_COMPILER_LAUNCHER=ccache
CMAKE_CXX_COMPILER_LAUNCHER=ccache` before configuring the desktop build and
`export EM_COMPILER_WRAPPER=ccache` before building for the browser. The
workflow below does the same, and keeps the cache from run to run.

## 4. Publish on GitHub Pages

Add `.github/workflows/pages.yml`:

```yaml
name: Pages
on:
  push: { branches: [main] }
  workflow_dispatch:
jobs:
  applet:
    uses: VaitkusM/applet-framework/.github/workflows/build-applet.yml@v0.7.5   # the release your submodule is at
    with:
      applet: my-applet
    permissions: { contents: read, pages: write, id-token: write }
```

and set the repository's Pages source to "GitHub Actions" (Settings → Pages,
or `gh api -X POST repos/OWNER/my-applet/pages -f build_type=workflow`). Each
push to `main` then builds the applet for the desktop and for the browser,
checks that its page starts, and publishes it at
`https://OWNER.github.io/my-applet/`. (Tests of your own run there too if the
project registers them with `enable_testing()` and `add_test()`.) The inputs
`framework` (where the framework's checkout is, default
`extern/applet-framework`) and `deploy` (default true) are optional.

To show it inside another web page, see [Embedding](embedding.md).

## Tips

- **Sliders take typed values.** A double-click on a slider (or Ctrl+click,
  Cmd+click on macOS) turns it into a text field; Enter applies the value,
  Escape drops it. Give sliders `ImGuiSliderFlags_AlwaysClamp`, so that a
  typed value cannot leave their range.

- Develop with the desktop build (fast compile, a normal debugger); switch to
  the browser build to check the result. Both run the same code.
- To work on the framework and an applet together, configure the applet with
  a local checkout instead of the submodule: write the `add_subdirectory` line
  with a cache variable, as applet-simple3d does (`-DAF_FRAMEWORK_DIR=...`).
- Keep the main thread responsive: there are no threads in the browser build.
  Split long computations across frames, or lower the resolution while the
  user drags.
- Hooks must not throw (except `onFile`, whose exceptions are shown as a
  status message). Catch errors where they occur and call `status()`.
- The script commands can change the scene at any time (`scene.clear`,
  `mesh.set`, ...). Do not keep indices into `scene.objects`; hold the
  `shared_ptr` that `scene.add` returns, or look objects up when needed.
