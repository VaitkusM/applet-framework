# Third-party components

| Component | Version | Used for | Licence |
|---|---|---|---|
| [Dear ImGui](https://github.com/ocornut/imgui) | 1.92.9b (docking) | user interface | MIT |
| [Eigen](https://eigen.tuxfamily.org) | 3.4.1 | linear algebra | MPL-2.0 (built with `EIGEN_MPL2_ONLY`) |
| [GLFW](https://www.glfw.org) | 3.4 | window and input on the desktop | zlib |
| [emscripten-glfw](https://github.com/pongasoft/emscripten-glfw) | bundled with Emscripten | window and input in the browser | Apache-2.0 |
| [nlohmann/json](https://github.com/nlohmann/json) | 3.12.0 | script command arguments | MIT |
| [stb](https://github.com/nothings/stb) image, image_write | pinned commit | PNG decoding and encoding | MIT / public domain |
| [doctest](https://github.com/doctest/doctest) | 2.5.3 | unit tests (not part of applets) | MIT |
| [glad](https://github.com/Dav1dde/glad) output | 2.0.8 | OpenGL loader on the desktop (`app/third_party/glad`) | CC0 / Apache-2.0 |
| `app/assets/environment.png` | – | environment map | from [geo-framework](https://github.com/salvipeter/geo-framework), MIT, © 2023 Peter Salvi |
| [Emscripten](https://emscripten.org) | see `emsdk-version.txt` | compiler toolchain and run-time library | MIT / NCSA |

Versions are pinned in `cmake/AfDeps.cmake`. The viewer design, the discrete
curvature formulas and the colour map follow geo-framework by Peter Salvi.

Optional scripting components (loaded only when used) are listed in
[scripting.md](scripting.md).
