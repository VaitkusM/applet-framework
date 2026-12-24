# applet-framework

A minimal C++ framework for **browser applets that show 2D and 3D geometry** —
curves, meshes, Bézier / B-spline / NURBS surfaces, point sets — with a
[Dear ImGui](https://github.com/ocornut/imgui) interface. An applet is one
small C++ program that runs in any modern browser (WebAssembly + WebGL2) and,
from the same source, as a desktop program.

**Live example:** <https://vaitkusm.github.io/applet-framework/>

```cpp
#include <af/af.hh>

struct Hello : af::App {
  void setup() override {                      // once, when the window exists
    scene.add<af::MeshObject>("mesh", af::readMesh(data, "obj"));
    fitView();
  }
  void gui() override {                        // every frame: Dear ImGui widgets
    if (beginSidebar("Hello")) {
      af::panels::display(style);              // shading, wireframe, curvature, ...
      endSidebar();
    }
  }
};
AF_MAIN(Hello)
```

## What you get

| | |
|---|---|
| **Rendering** | Lit surfaces, scalar-field colour maps with iso-lines, slicing, isophotes, environment mapping, wireframe; control points and curves as lit spheres and cylinders or flat dots and lines, in pixel sizes; transparency; several views per applet |
| **Geometry kernel** (`af_geom`) | Triangle meshes, OBJ / PLY / STL / OFF readers, normals, mean and Gauss curvature, iso-lines of scalar fields, ray picking of mesh points, NURBS curves and surfaces — plain C++ on [Eigen](https://eigen.tuxfamily.org), usable without any graphics |
| **Interaction** | Orbit camera, picking and dragging of vertices and control points |
| **Pictures and videos** | Decoding of PNG, JPEG, BMP, GIF and TGA files, and of frames of a video (the browser's decoder; ffmpeg on the desktop), as textures |
| **Languages** | Interface texts looked up per language (English and Hungarian for the framework's own panels), and a font that has the letters |
| **Scripting** | One command interface for JavaScript, Python (in the browser via Pyodide, or a local process) and Julia |
| **Embedding** | Every applet is a static site: host it on GitHub Pages and embed it in any page with an `<iframe>` |
| **Efficiency** | Compiled C++ with SIMD; frames are drawn only when something changes |

## Quick start

```sh
git clone https://github.com/VaitkusM/applet-framework && cd applet-framework

# Desktop build (needs CMake >= 3.24, Ninja and a C++20 compiler)
cmake --preset native && cmake --build --preset native
./build/native/examples/hello/hello

# Browser build
tools/setup-emsdk.sh            # once: installs the pinned Emscripten SDK
source tools/env.sh
cmake --preset web && cmake --build --preset web
python3 -m http.server -d build/web/dist/hello 8000    # open http://localhost:8000
```

To write your own applet, start from [`examples/hello`](examples/hello) and
read [docs/creating-an-applet.md](docs/creating-an-applet.md).

## Documentation

- [Getting started](docs/getting-started.md) — build, run, test
- [Creating an applet](docs/creating-an-applet.md) — a new repository on top of the framework
- [Architecture](docs/architecture.md) — how the pieces fit together
- [Scripting](docs/scripting.md) — commands; JavaScript, Python and Julia
- [Embedding](docs/embedding.md) — live demos inside web pages
- [AGENTS.md](AGENTS.md) — orientation for coding agents

## Applets built with it

- [applet-simple3d](https://github.com/VaitkusM/applet-simple3d) — a minimal 3D viewer for meshes and Bézier surfaces
- [applet-multisided](https://github.com/VaitkusM/applet-multisided) — a viewer and editor for ribbon-based multi-sided surface patches
- [applet-curves](https://github.com/VaitkusM/applet-curves) — free-form curves in the plane with their blending functions and knots: the framework's 2D side
- [applet-polyhedral](https://github.com/VaitkusM/applet-polyhedral) — polyhedral design: a smooth surface of one multi-sided patch per face of a polyhedral cage, computed by a Scheme program that can be changed while the applet runs

## Licence

MIT, see [LICENSE](LICENSE). Third-party components and their licences are
listed in [docs/third-party.md](docs/third-party.md).
