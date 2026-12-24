# Architecture

The framework is two libraries and a handful of web files.

```
                 Eigen
                   │
              ┌────┴────┐
              │ af_geom │   meshes, file formats, curvature, NURBS, colours      geom/
              └────┬────┘   (no graphics, unit-tested)
 Dear ImGui ─┐     │
 GLFW ───────┼─────┤
 JSON ───────┘ ┌───┴───┐
               │  af   │    App, View, Renderer, Scene, HandleEditor,             app/
               └───┬───┘    panels, commands, platform
                   │
              your applet   one class derived from af::App
                   │
   browser: index.html + af.js (+ embed.js, bridge.js, pyodide-host.js)           web/
```

## One code base, two targets

The same C++ is compiled for the desktop (GLFW + OpenGL 3.3 core) and for the
browser (Emscripten: WebAssembly + WebGL2, with GLFW provided by Emscripten's
`contrib.glfw3` port). The code restricts itself to what both offer:

- rendering uses the common subset of WebGL2 and OpenGL 3.3 (shaders are
  written in GLSL ES 3.00 and get a different `#version` line per target);
- there are no threads and no blocking calls;
- files are read through callbacks (`af/platform.hh`), because a browser has
  no file system and everything in it is asynchronous;
- the frames of a video come through callbacks too, from whichever decoder
  the platform has: a `<video>` element in the browser, the `ffmpeg` program
  on the desktop, run once per frame from `platform::poll()`, which the
  `App` calls every turn of its loop.

Differences are confined to `app/src/platform_web.cc` / `platform_native.cc`,
a few lines of `app/src/app.cc`, `app/include/af/gl.hh`, the shader preamble
in `app/src/gpu.cc` and the exported entry point in `app/src/commands.cc`.

## A frame

`App::run()` creates the window and then calls `App::frame()` once per display
refresh. A frame is drawn only if something happened (input, a script
command, `requestRedraw()`); otherwise `frame()` returns immediately and the
applet costs nothing. When a frame is drawn:

1. Dear ImGui starts a frame; the main view's rectangle is what the menu bar
   and sidebar leave free.
2. `gui()` — the applet builds its interface. `viewWidget()` calls made here
   reserve rectangles for additional views.
3. Mouse input that the interface did not take goes to the `HandleEditor`
   (picking and dragging) and then to the main view's camera. `onEdit()` and
   `onKey()` are called. A selected handle is dragged along arrows: the
   coordinate axes, or the directions its object gives with
   `Object::handleAxes()` (two, say, for a handle confined to a plane).
4. The scene is drawn into the main view, then `draw()` for custom drawing.
5. Dear ImGui is rendered on top. Additional views are drawn from draw-list
   callbacks at the position of their window in the stacking order, into a
   scissored part of the same framebuffer.

## Scene, style and views

A `Scene` is a list of `Object`s. An object knows its bounds and draws itself
with the `Renderer` it is handed; it may expose scalar **fields** (values per
vertex, shown through a colour map) and **handles** (points the user can
drag). How things look is not stored in the objects: a `Style` — shading mode,
wireframe, field, colour map, range — is passed to every draw call. One scene
can therefore be shown differently in different views, and an applet can keep
several scenes (for example a surface and its parametric domain) and draw
each into its own `View`.

GPU resources are created lazily inside `draw()` and refreshed when the
object's revision counter says its data changed, so objects can be created
and modified anywhere, at any time.

## Rendering

What is drawn, and with which shader programs (`app/src/shaders.hh`):

- **Surfaces**: lighting, the colour maps, iso-lines, slicing stripes,
  isophote rings and the environment map are all computed per fragment from
  position, normal and one scalar attribute. Changing the shading mode or the
  range never re-uploads geometry. Wireframe is the mesh's unique edges drawn
  as lines over a polygon-offset fill.
- **Lines** and **points**: one instance per segment / point, expanded in the
  vertex shader to a screen-space quad of constant pixel size (WebGL cannot
  draw wide lines).
- **Iso-lines** of several fields at once are not a shader effect:
  `af::isolines()` (in `af_geom`) finds them as points on mesh edges, which
  are then placed on any embedding of the mesh and drawn as lines.
- **Picking a point of a mesh** is done on the CPU as well: `af::intersect()`
  (in `af_geom`) gives the triangle and barycentric weights where the ray of
  `View::ray()` meets a mesh, `af::locate()` the same for a position in a
  planar triangulation, and `af::interpolate()` the value there of anything
  given per vertex.
- **Tubes** and **spheres** (`Style::solidMarkers`): the same instances drawn
  as a small cylinder or sphere mesh whose radius is computed per vertex to
  cover a given number of pixels. They are real, lit geometry, so they hide
  and are hidden correctly and need no depth bias.

Transparency (`Style::surfaceOpacity`, `markerOpacity`) is drawn without
sorting: a scene is drawn in two passes, everything opaque first and then
everything transparent, blended and without writing depth; a transparent mesh
draws its far side before its near side. Objects need not know: the renderer
skips in each pass the draw calls that belong to the other.

Picking is done on the CPU: handles are projected to the screen and the
nearest one within a few pixels wins. This is exact, needs no extra render
pass, and works the same in every view.

## Texts

Every text of the interface is written in English and looked up by
`af::tr()` in a table for the current language (`af/i18n.hh`); the English
text is the key, and its own fallback. The framework's tables are compiled
in (`app/src/i18n_hu.cc`), applets add theirs in `setup()`. Two fonts are
embedded, both scalable and rasterised glyph by glyph as texts need them:
Dear ImGui's compact one, and a subset of DejaVu Sans that supplies what the
first lacks or, if the applet says so (`App::Config::font`), sets everything.

## Scripting

Everything that drives an applet from outside goes through one registry of
**commands** (`af/commands.hh`): a name, JSON arguments and optional binary
arrays in; JSON and arrays out. The browser module exports a single function
that runs a command; `web/af.js` wraps it for JavaScript, the Pyodide host
wraps that for Python in the browser, and the WebSocket bridge forwards the
same messages to a local Python or Julia process. A command registered by an
applet is therefore available in all of these at once. See
[scripting.md](scripting.md).

## Build system

- `cmake/AfFlags.cmake` — the `af_flags` interface target: language level and,
  for Emscripten, the exception model and SIMD. Everything links it, so all
  translation units agree.
- `cmake/AfDeps.cmake` — pinned downloads of the dependencies, wrapped in
  small targets. A consumer may predefine a target (for example
  `Eigen3::Eigen`) to substitute its own copy.
- `cmake/AfApplet.cmake` — `af_add_applet()`, which holds the Emscripten
  link settings of an applet and assembles the `dist/` directory, and `af_embed_asset()`,
  which compiles a binary file into a library.
- `cmake/AfShell.cmake` — writes an applet's `index.html` after every link,
  stamped with a hash of the files it loads. The page requests all of them
  with `?v=<hash>`, so a browser or CDN cache can never pair the JavaScript
  of one build with the WebAssembly of another.
- `.github/workflows/build-applet.yml` — a reusable workflow that applet
  repositories call to test, build and publish on GitHub Pages.

## Design decisions

| Decision | Reason |
|---|---|
| Dear ImGui on GLFW | One mature GUI and input layer for desktop and browser, HiDPI included; the applet code is identical on both. |
| WebGL2 rather than WebGPU | Available in every current browser, and enough for this kind of content. The `Renderer` is the only place that would change. |
| No threads | GitHub Pages cannot send the HTTP headers that WebAssembly threads require. |
| Applet fills its page; embedding by `<iframe>` | Keyboard focus, styles and memory are isolated per applet, and removing the frame frees everything. |
| Render on demand | An embedded demo must not drain a laptop battery while the reader scrolls past it. |
| Dependencies fetched by CMake, no submodules | An applet needs exactly one submodule (the framework) and a non-recursive clone. |
| Commands instead of an exported C API | One definition serves JavaScript, Python and Julia, and applets can add commands without touching any binding code. |
