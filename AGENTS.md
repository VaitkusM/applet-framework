# Notes for coding agents

Read this first; it is the shortest path to a correct change.

## Layout

| Path | What |
|---|---|
| `geom/` | `af_geom`: numerical / geometry kernel. Eigen only, no graphics. Unit-tested (doctest). |
| `app/` | `af`: App, View / Camera, Renderer, Scene and objects, HandleEditor, panels, commands, platform layer. |
| `app/assets/` | Files compiled into `af`: the environment map, the text font (`README.md` there says how the font was made). |
| `app/src/shaders.hh` | All GLSL. Written for GLSL ES 3.00; must also compile as `#version 330 core`. |
| `web/` | The page around an applet (`shell.html`), its JavaScript API (`af.js`), embedding, bridge, Pyodide. |
| `cmake/` | `AfApplet.cmake` (`af_add_applet`, the Emscripten link settings of applets), `AfDeps.cmake` (pinned dependencies), `AfFlags.cmake`. |
| `examples/hello/` | Smallest applet; the template for new ones and the CI smoke test. |
| `examples/media/` | Pictures, videos and an interface in two languages; the browser tests of these run against it. |
| `script/` | Python and Julia client packages. |
| `tools/` | `setup-emsdk.sh`, `env.sh`, `drive.mjs` (headless-browser test driver), `test-web.mjs` (bridge, Python console, embedding and media tests), `browser.mjs` (their shared helpers). |

## Build and test (always do both targets)

```sh
cmake --preset native && cmake --build --preset native && ctest --preset native
source tools/env.sh
cmake --preset web && cmake --build --preset web && ctest --preset web
```

See a result without a human:

```sh
./build/native/examples/hello/hello --screenshot=/tmp/hello.png      # desktop
(cd tools && npm install)                                            # once
node tools/drive.mjs build/web/dist/hello --out /tmp/hello-web.png \
     --eval "af.call('style.set', {shading: 'isophotes'})"           # browser
```

`drive.mjs` exits non-zero on page errors; `af.call(name, args, arrays)` runs
any script command (`af.call('help').result` lists them).

## Rules that are easy to break

- **Two targets, one code path.** `__EMSCRIPTEN__` conditionals belong in
  `app/src/platform_*.cc`, `app/src/app.cc` and `app/include/af/gl.hh`; the
  only others are the shader preamble in `app/src/gpu.cc` and the exported
  entry point at the end of `app/src/commands.cc`.
- **GL subset.** Use only what exists in both WebGL2 and OpenGL 3.3 core: no
  `glPolygonMode`, no wide lines, no geometry shaders, no `GL_QUADS`.
- **Render on demand.** Nothing is drawn while idle. Code that changes the
  picture outside the `App` hooks must call `App::requestRedraw()`.
- **No blocking.** There are no threads in the browser build and the main
  thread must stay responsive; file access is callback-based (`af/platform.hh`).
  Work that takes long is cut into steps that `platform::poll()` takes one
  at a time (the desktop's video decoding, which runs ffmpeg once per frame).
- **Emscripten flags live in the framework** (`cmake/AfFlags.cmake`,
  `cmake/AfApplet.cmake`; the GLFW port in `app/CMakeLists.txt`), never in
  an applet's CMakeLists. Exception mode and SIMD must match across
  all translation units.
- **Scripting goes through commands** (`af/commands.hh`). Do not export extra
  C functions; register a command and every language gets it.
- **`af_geom` stays graphics-free** and every public function there has a test.
- Exceptions: parsers throw `af::Error`; `App` hooks other than `onFile` must
  not let exceptions escape. (If one does, the frame is abandoned and the
  applet shows "Internal error: ..." — a safety net, not a way to report
  errors: use `status()`.)
- **No frame inside a frame.** `renderFrame()` and `screenshot()` are for code
  between frames (script commands); from a hook — a menu item, a button — use
  `capture()`, which delivers the picture when the frame is complete.
- **Commands are all-or-nothing**: validate every argument before changing
  anything, and throw `af::Error` on failure so that scripts see it.
- Comments explain *why*; public declarations state units and conventions
  (pixels are logical pixels, origin top-left; triangles are counter-clockwise
  seen from outside; angles are radians unless the name says degrees).

## Adding things

- **A new kind of scene content** → derive from `af::Object`, implement
  `bounds()` and `draw()`; see `PointsObject` in `app/src/scene.cc` for the
  smallest example.
- **A new shading mode** → `Shading` in `af/style.hh`, the constants and a
  branch in `kMeshFragment`, a label in `panels.cc`, a name in `app_commands.cc`.
- **A new script command** → `af::commands().add(...)` in the applet's
  `setup()`, or in `app/src/app_commands.cc` if every applet should have it;
  document it in `docs/scripting.md`.
- **A new text in the framework's interface** → wrap it in `af::tr()` (or
  `af::trId()` for the label of a widget) and add its translation to every
  table (`app/src/i18n_hu.cc`).
- **A new language** → for the framework's own texts a table
  `app/src/i18n_<code>.cc` like the Hungarian one, added in `app/src/i18n.cc`;
  for an applet's texts `af::addTranslations(code, table)` in its `setup()`.
  See `af/i18n.hh`.
- **A new dependency** → pin it in `cmake/AfDeps.cmake` and list it in
  `docs/third-party.md`.
