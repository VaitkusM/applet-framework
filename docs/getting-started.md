# Getting started

## Requirements

| For | You need |
|---|---|
| Desktop build | CMake ≥ 3.24, [Ninja](https://ninja-build.org), a C++20 compiler (Clang, GCC or MSVC). On Linux also the X11 / Wayland and OpenGL development packages: `sudo apt install xorg-dev libgl1-mesa-dev libwayland-dev libxkbcommon-dev` |
| Browser build | The above, plus the Emscripten SDK (installed by `tools/setup-emsdk.sh`) |
| Browser tests | Node.js (comes with the Emscripten SDK) and Google Chrome |
| Videos on the desktop (optional) | [ffmpeg](https://ffmpeg.org) (with `ffprobe`) on the `PATH`: `af::platform::decodeVideo` runs it. Without it applets report that they cannot read videos, and the test of that is skipped. The browser build needs nothing |

All libraries (Eigen, Dear ImGui, GLFW, …) are downloaded by CMake at
configure time; there are no git submodules.

## Build and run

```sh
# Desktop
cmake --preset native
cmake --build --preset native
./build/native/examples/hello/hello

# Browser
tools/setup-emsdk.sh          # once; installs the version in emsdk-version.txt into ~/emsdk
source tools/env.sh           # in every new shell
cmake --preset web
cmake --build --preset web
python3 -m http.server -d build/web/dist/hello 8000     # then open http://localhost:8000
```

A browser build is a directory of static files (`build/web/dist/<applet>/`):
`index.html`, the applet as `<applet>.js` + `<applet>.wasm`, its data as
`<applet>.data`, and a few helper scripts. Copy it to any web server. It must
be served over HTTP(S) — opening `index.html` from the file system does not
work, because browsers refuse to load WebAssembly from `file://` URLs.
`index.html` refers to the other files with a version (`?v=...`) that changes
with every build, so a redeployed applet is picked up without a hard reload
once the page itself has been refreshed.

The presets `native-debug` and `web-debug` build without optimisation and with
extra run-time checks.

## Test

```sh
ctest --preset native         # unit tests: geometry kernel, script commands, view maths, images, translations
ctest --preset web            # the same tests compiled to WebAssembly, run by Node.js
```

To look at an applet without a person in front of the screen:

```sh
./build/native/examples/hello/hello --screenshot=hello.png

(cd tools && npm install)     # once
node tools/drive.mjs build/web/dist/hello --out hello-web.png \
     --eval "af.call('style.set', {shading: 'isophotes'})"
```

`tools/drive.mjs` serves the directory, opens it in headless Chrome, runs
JavaScript against the applet's [script interface](scripting.md) and saves
screenshots. It fails if the page reports an error, which makes it a
convenient smoke test.

## Start-up options

Applets read options from the page URL in the browser and from the command
line on the desktop:

| Browser | Desktop | Meaning |
|---|---|---|
| `?file=URL` (repeatable) | `path` arguments | files handed to the applet at start-up |
| `?embed` | `--embed` | start with the sidebar hidden, for small embedded views |
| `?lang=hu` | `--lang=hu` | the language of the interface (default `en`); texts that the applet has no translation for stay English ([interface languages](creating-an-applet.md#interface-languages)) |
| `?bridge=ws://127.0.0.1:PORT/TOKEN` | – | connect to a local Python or Julia process ([scripting](scripting.md)) |
| `?python` or `?python=URL` | – | open the in-browser Python console ([scripting](scripting.md)) |
| – | `--screenshot=file.png` | draw the start-up state, save it and quit |

## Next steps

- [Creating an applet](creating-an-applet.md)
- [Architecture](architecture.md)
