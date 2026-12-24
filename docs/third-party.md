# Third-party components

| Component | Version | Used for | Licence |
|---|---|---|---|
| [Dear ImGui](https://github.com/ocornut/imgui) | 1.92.9b (docking) | user interface | MIT |
| [Eigen](https://eigen.tuxfamily.org) | 3.4.1 | linear algebra | MPL-2.0 (built with `EIGEN_MPL2_ONLY`) |
| [GLFW](https://www.glfw.org) | 3.4 | window and input on the desktop | zlib |
| [emscripten-glfw](https://github.com/pongasoft/emscripten-glfw) | bundled with Emscripten | window and input in the browser | Apache-2.0 |
| [nlohmann/json](https://github.com/nlohmann/json) | 3.12.0 | script command arguments | MIT |
| [stb](https://github.com/nothings/stb) image, image_write | pinned commit | decoding of images (PNG, JPEG, BMP, GIF, TGA), PNG encoding | MIT / public domain |
| [doctest](https://github.com/doctest/doctest) | 2.5.3 | unit tests (not part of applets) | MIT |
| [glad](https://github.com/Dav1dde/glad) output | 2.0.8 | OpenGL loader on the desktop (`app/third_party/glad`) | CC0 / Apache-2.0 |
| `app/assets/environment.png` | – | environment map | from [geo-framework](https://github.com/salvipeter/geo-framework), MIT, © 2023 Peter Salvi |
| [DejaVu Sans](https://dejavu-fonts.github.io) (`app/assets/DejaVuSans-subset.ttf`) | 2.37, a subset | text font of the interface, and the letters the compact font lacks | [Bitstream Vera / Arev licence](../app/assets/DejaVuSans-LICENSE.txt) (free to use, embed and redistribute; DejaVu's own changes are in the public domain), © 2003 Bitstream, Inc., © 2006 Tavmjong Bah |
| [Emscripten](https://emscripten.org) | see `emsdk-version.txt` | compiler toolchain and run-time library | MIT / NCSA |

Versions are pinned in `cmake/AfDeps.cmake`. The viewer design, the discrete
curvature formulas and the colour map follow geo-framework by Peter Salvi.

## Scripting (optional, used only when asked for)

| Component | Version | Used for | Licence |
|---|---|---|---|
| [Pyodide](https://pyodide.org) | 314.0.8 | Python in the browser; loaded from the jsDelivr CDN at run time, not bundled | MPL-2.0 |
| [websockets](https://github.com/python-websockets/websockets) | ≥ 15 | bridge server of the Python package | BSD-3-Clause |
| [numpy](https://numpy.org) | ≥ 1.21 | arrays in the Python package | BSD-3-Clause |
| [puppeteer-core](https://pptr.dev) | 24 | drives headless Chrome in the browser tests (`tools/`); not part of applets | Apache-2.0 |
| [HTTP.jl](https://github.com/JuliaWeb/HTTP.jl), [JSON.jl](https://github.com/JuliaIO/JSON.jl) | 2, 1 | bridge server of the Julia package | MIT |
