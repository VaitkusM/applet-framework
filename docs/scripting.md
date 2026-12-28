# Scripting

Everything an applet can be told from the outside is a **command**: a name,
JSON arguments and optional numeric arrays in; a JSON result and optional
arrays out. One registry of commands serves every language:

| From | How | Transport |
|---|---|---|
| JavaScript on the applet's page | `af.call(name, args, arrays)` ([web/af.js](../web/af.js)) | direct call into WebAssembly |
| JavaScript on a page that embeds the applet | `element.afApplet.call(...)` ([web/embed.js](../web/embed.js)) | `postMessage` |
| Python in the browser | `?python` console, `app.call(...)` | Pyodide, direct call |
| Python on your computer | `appletfw.serve(...)` ([script/python](../script/python)) | WebSocket on loopback |
| Julia on your computer | `AppletBridge.serve(...)` ([script/julia/AppletBridge](../script/julia/AppletBridge)) | WebSocket on loopback |

A command registered in C++ is available in all of them at once.

- [How a command is called](#how-a-command-is-called) — start here
- [Quick starts](#quick-starts): [JavaScript](#javascript) · [Python in the browser](#python-in-the-browser) · [Python on your computer](#python-on-your-computer) · [Julia](#julia)
- [Built-in commands](#built-in-commands)
- [Adding commands to an applet](#adding-commands-to-an-applet)
- [The wire format](#the-wire-format)
- [Security](#security)
- [Limitations](#limitations)
- [Testing](#testing)

## How a command is called

A call has up to three parts, and so has its answer:

| Part | What it is | Example |
|---|---|---|
| the **name** | which command | `"mesh.set"` |
| the **arguments** | named values: strings, numbers, true / false, lists such as `[x, y, z]`. Leave out the optional ones you do not want to set; a command without arguments is called with the name alone | `{"name": "m"}` |
| the **arrays** | named blocks of numbers — points, triangles, values per vertex — which would be clumsy as arguments | `points`, `triangles` |
| the **result** | what the command "returns": an object with named values, a list, or nothing | `{"frames": 12, "objects": 1}` |
| the **returned arrays** | named blocks of numbers again | `points`, `triangles` |

The same three calls — one with arguments only, one that sends arrays, one
that gets a result and one that gets arrays back — in each language:

```python
# Python (in the browser's console, or with the package appletfw)
app.call("style.set", {"shading": "isophotes", "wireframe": True})   # arguments: a dict
app.call("mesh.set", {"name": "m"}, points=P, triangles=T)           # arrays: keyword arguments
camera = app.call("camera.get")                                       # the result: here a dict
camera["distance"]
result, arrays = app.call("mesh.get", {"name": "m"}, return_arrays=True)
arrays["points"]                                                      # a numpy array, N x 3
```

```julia
# Julia (the package AppletBridge)
call(app, "style.set", (; shading="isophotes", wireframe=true))       # arguments: a named tuple
call(app, "mesh.set", (; name="m"); points=P, triangles=T)            # arrays: keyword arguments
camera = call(app, "camera.get").result                               # the result: here a Dict
camera["distance"]
arrays = call(app, "mesh.get", (; name="m")).arrays
arrays["points"]                                                      # a Matrix, N x 3
```

```js
// JavaScript (the browser's developer console on the applet's page)
af.call('style.set', { shading: 'isophotes', wireframe: true });      // arguments: an object
af.call('mesh.set', { name: 'm' }, { points: P, triangles: T });      // arrays: typed arrays, third argument
const camera = af.call('camera.get').result;                          // the result
camera.distance;
const { points } = af.call('mesh.get', { name: 'm' }).arrays;         // a Float64Array with .shape [N, 3]
```

A command that cannot do what it is asked — an unknown name, a missing or
misspelt argument, a value out of range — changes nothing and reports why:
`appletfw.CommandError` in Python, `CommandError` in Julia, an `Error` in
JavaScript, each with the applet's own message.

### Finding out what a command takes

Every applet describes its own commands; ask it. Without an argument, `help`
explains the above and lists the commands with a line each. With the name of
a command it describes that one in full; with any other text, all the
commands that have it in their name:

```python
app.help()              # how to call, and the list
app.help("mesh.set")    # one command: arguments, arrays, what it returns, an example
app.help("mesh")        # the same for every command with "mesh" in its name
```

(`AppletBridge.help(app, "mesh.set")` in Julia, `af.help('mesh.set')` in
JavaScript.) A description looks like this:

```
lines.set
    Add lines to the scene: one polyline, or separate segments. An object of
    the same name is replaced.
    Arguments:
      name    string - what to call them
      color   [r, g, b], optional - each from 0 to 1
      width   number, optional - in pixels
      closed  true or false, optional - join the end of the polyline to its
              start (default false)
    Arrays (one of the two):
      points    N x 3 numbers - the points of a polyline, in order
      segments  2N x 3 numbers - N separate segments, two rows each
    Example:
      app.call("lines.set", {"name": "path", "color": [1, 0, 0], "width": 3}, points=points)
```

- **Arguments** are the names to use in the dict (named tuple, object), each
  with the kind of value it takes; "optional" ones may be left out.
- **Arrays** are sent along under these names; `N x 3` means N rows of three
  numbers.
- **Returns** lists the names in the result; **Returns arrays** the arrays
  that come back.
- **Example** is a call that works as it stands, in the language you are
  asking from — given the objects and arrays it names.

The raw text is what the `help` command itself returns
(`app.call("help")["lines.set"]`), the same in every language.

## Conventions

- **Points** are `N x 3` arrays of floats, one point per row.
- **Triangles** are `M x 3` arrays of vertex indices, **0-based**,
  counter-clockwise seen from outside. (The Julia package converts from and to
  Julia's 1-based indices in its convenience functions.)
- **Colours** are `[r, g, b]` with components in [0, 1].
- Arrays may have any numeric element type; the applet converts (points to
  `float64`, indices to `uint32`). Results come back as `float64` / `uint32` /
  `uint8`.
- A failing command changes nothing and reports an error message; each client
  turns it into its language's exception.

## Quick starts

The examples build the same thing in every language: a bumpy square mesh
coloured by its height, read back, and saved as a picture. All of them are
exercised by the test suite ([Testing](#testing)).

### JavaScript

On the applet's own page the running applet is `window.af`; try it in the
browser's developer console:

```js
af.help();                                       // how commands are called, and the list of them
af.help('mesh.set');                             // one command in full
af.call('style.set', { shading: 'isophotes' });

// Arrays are typed arrays; a `shape` property makes them N x 3.
const points = Object.assign(new Float64Array([0, 0, 0,  1, 0, 0,  0, 1, 0]), { shape: [3, 3] });
const triangles = Object.assign(new Uint32Array([0, 1, 2]), { shape: [1, 3] });
af.call('mesh.set', { name: 'tri' }, { points, triangles });
af.call('mesh.setField', { name: 'tri', field: 'height' }, { values: new Float64Array([0, 1, 2]) });
af.call('style.set', { shading: 'field', field: 'height' });

const { arrays } = af.call('mesh.get', { name: 'tri' });   // arrays.points: Float64Array, shape [3, 3]
const png = af.screenshot();                                // a Blob
```

`call` is synchronous, returns `{ result, arrays }` and throws an `Error` if
the command fails. From a page that *embeds* the applet the same call is
asynchronous; see [embedding.md](embedding.md#calling-commands-from-the-host-page).

### Python in the browser

Add `?python` to the applet's address, e.g.
`https://vaitkusm.github.io/applet-simple3d/?python`. A console appears under
the applet; nothing needs to be installed. It runs
[Pyodide](https://pyodide.org) 314.0.8 (CPython 3.14, numpy 2.4), downloaded
on first use (about 9 MB, a few seconds), and starts with `appletfw` imported
and `app` connected to the applet on the page:

```python
import numpy as np

n = 40
x, y = np.meshgrid(np.linspace(-1, 1, n), np.linspace(-1, 1, n), indexing="ij")
z = 0.3 * np.sin(3 * x) * np.cos(3 * y)
points = np.column_stack([x.ravel(), y.ravel(), z.ravel()])
i, j = np.meshgrid(np.arange(n - 1), np.arange(n - 1), indexing="ij")
a = (i * n + j).ravel()
triangles = np.concatenate([np.column_stack([a, a + n, a + 1]),
                            np.column_stack([a + 1, a + n, a + n + 1])])

app.call("scene.clear")
app.set_mesh("grid", points, triangles)
app.set_field("grid", "height", z.ravel())
app.style(shading="field", field="height")
app.fit()

V, F = app.get_mesh("grid")        # numpy arrays again: (1600, 3) float64, (3042, 3) uint32
png = app.screenshot()             # bytes of a PNG file
```

*Run* or Ctrl+Enter (⌘+Enter) runs the editor's content; output, the value of
a final expression and tracebacks appear on the right. Variables persist
between runs. Packages that Pyodide ships (scipy, sympy, ...) are downloaded
when the code imports them. The ▾ button collapses the console.

`?python=<url>` loads a script into the editor. A script from the applet's
own site (e.g. `?python=demo.py`, with `demo.py` published next to the applet
through `af_add_applet(... FILES demo.py)`) also runs at once. A script from
another site is only shown, to be read and run by hand: otherwise a link
could run somebody's code on the applet's site unseen.

### Python on your computer

```sh
pip install ./script/python        # the package "appletfw"; needs numpy and websockets
```

```python
import appletfw, numpy as np

app = appletfw.serve("https://vaitkusm.github.io/applet-simple3d/")   # or a build/web/dist/<name> directory
# ... the same code as above works unchanged ...
app.set_mesh("grid", points, triangles)
open("grid.png", "wb").write(app.screenshot())
app.close()
```

`serve` downloads the applet once (into `~/.cache/appletfw`), serves that
copy at `http://127.0.0.1:<port>/`, opens it in your default browser and
returns when the page has connected back. Calls are synchronous; they may come
from any thread, a REPL or a notebook. The corner of the page shows the state
of the connection. The full interface:

| | |
|---|---|
| `appletfw.serve(source, *, open_browser=True, timeout=30.0, refresh=False)` | Start. `source`: directory or URL. `open_browser`: `True`, `False` (print the address) or a function called with the address. `refresh=True` downloads a published applet again. |
| `appletfw.connect()` | The applet of the current page, inside Pyodide. |
| `app.call(name, args=None, *, return_arrays=False, **arrays)` | Run a command; returns its result, or `(result, arrays)` with `return_arrays=True`. Keyword arguments are the arrays to send. |
| `app.set_mesh(name, points, triangles)`, `app.get_mesh(name)` | A triangle mesh; `get_mesh` returns `(points, triangles)`. |
| `app.set_field(name, field, values)`, `app.get_field(name, field)` | A scalar per vertex. |
| `app.set_lines(name, points=None, *, segments=None, closed=False, color=None, width=None)` | A polyline, or separate segments. |
| `app.set_points(name, points, *, color=None, size=None)` | A point set. |
| `app.style(**options)` | Set display options; returns all of them. |
| `app.fit()`, `app.screenshot()`, `app.help()` | Frame the scene; PNG bytes; print the commands with what they do (`app.help("camera")`: those with "camera" in the name). |
| `app.close()`, `with appletfw.serve(...) as app:` | Disconnect and stop the servers. |
| `appletfw.CommandError` | Raised when the applet rejects a command. |

### Julia

```julia
using Pkg; Pkg.develop(path="script/julia/AppletBridge")
using AppletBridge

app = AppletBridge.serve("https://vaitkusm.github.io/applet-simple3d/")

n = 40
xs = range(-1, 1; length=n)
points = [(x, y, 0.3 * sin(3x) * cos(3y)) for x in xs for y in xs]    # a vector of points, or an N×3 matrix
index(i, j) = (i - 1) * n + j
triangles = NTuple{3,Int}[]
for i in 1:n-1, j in 1:n-1                                             # 1-based, as usual in Julia
    push!(triangles, (index(i, j), index(i + 1, j), index(i, j + 1)))
    push!(triangles, (index(i, j + 1), index(i + 1, j), index(i + 1, j + 1)))
end

call(app, "scene.clear")
set_mesh!(app, "grid", points, triangles)
set_field!(app, "grid", "height", last.(points))
style!(app; shading="field", field="height")
fit!(app)

V, F = get_mesh(app, "grid")       # 1600×3 Matrix{Float64}, 3042×3 Matrix{Int} (1-based)
write("grid.png", screenshot(app))
close(app)
```

> **Indices.** `set_mesh!` and `get_mesh` speak Julia: triangles are 1-based.
> The raw `call` does not convert anything, so
> `call(app, "mesh.get", (; name="grid")).arrays["triangles"]` is 0-based.
>
> **Layout.** Arrays keep their shape across the bridge: an N×3 matrix here is
> an `N x 3` array in the applet (the package reorders the elements between
> Julia's column-major and the wire's row-major storage).

| | |
|---|---|
| `AppletBridge.serve(source; open_browser=true, timeout=30, refresh=false)` | As in Python; `AppletBridge.serve(source) do app ... end` closes at the end. |
| `call(app, name, args=(;); arrays...)` | Run a command; returns `(; result, arrays)`. |
| `set_mesh!(app, name, points, triangles)`, `get_mesh(app, name)` | Points: N×3 matrix or vector of points; triangles: M×3 matrix or vector of triples, 1-based. |
| `set_field!(app, name, field, values)`, `get_field(app, name, field)` | A scalar per vertex. |
| `set_lines!(app, name, points; closed, color, width)`, `set_lines!(app, name; segments, ...)` | A polyline, or separate segments. |
| `set_points!(app, name, points; color, size)` | A point set. |
| `style!(app; options...)` | Set display options; returns all of them. |
| `fit!(app)`, `screenshot(app)`, `AppletBridge.help(app)` | Frame the scene; PNG bytes; print the commands with what they do (`AppletBridge.help(app, "camera")`: those with "camera" in the name). |
| `close(app)` | Disconnect and stop the server. |
| `CommandError` | Thrown when the applet rejects a command. |

## Built-in commands

Every applet has these (registered in
[app/src/app_commands.cc](../app/src/app_commands.cc)); the `help` command
lists what a particular applet offers, including its own, each with its
arguments, arrays, result and an example ([Finding out what a command
takes](#finding-out-what-a-command-takes)); the tables below are a summary.
`{...}` are the arguments, `?` marks optional ones. A command without a
listed result returns nothing (`null`, `None`, `nothing`).

### Scene

| Command | Arguments | Arrays in | Result |
|---|---|---|---|
| `scene.list` | | | `[{name, visible, min, max}]`: every object with its bounding box (`min` / `max` are missing for an empty object) |
| `scene.clear` | | | Removes all objects |
| `object.remove` | `{name}` | | |
| `object.show` | `{name, visible?}` (default `true`) | | |
| `object.handles` | `{name}` | → `points` (N×3) | The object's draggable points, as offered with the current display options |
| `object.moveHandle` | `{name, index, position}` | | Moves one handle (a mesh vertex, a control point) as if dragged; the applet's `onEdit` runs |

### Content

| Command | Arguments | Arrays in | Result |
|---|---|---|---|
| `mesh.set` | `{name}` | `points` (N x 3), `triangles` (M x 3) | Adds the mesh, replacing an object of that name |
| `mesh.get` | `{name}` | | arrays `points` (N x 3, f8), `triangles` (M x 3, u4) |
| `mesh.setPoints` | `{name}` | `points` (N x 3) | Moves the vertices; the triangles stay |
| `mesh.setField` | `{name, field, floor?, label?}` | `values` (N) | Attaches a scalar per vertex under the name `field`. A value that is NaN means "none at this vertex": the triangles around it are drawn grey and the range does not count it. `floor`: the least value the field can have (0 for a measure of distortion, say); its automatic range then starts there and the blue – green – red colours run from blue there. `label`: what the colour bar calls the field |
| `mesh.getField` | `{name, field, smoothing?}` | | array `values` (N, f8). `"mean"` and `"gauss"` are the built-in curvatures; with `smoothing` (0 to 50) as they are shown with that many Laplace passes |
| `lines.set` | `{name, color?, width?, closed?}` | `points` (N x 3: a polyline) or `segments` (2N x 3: N separate segments) | `width` in pixels; `closed` joins the ends of a polyline |
| `points.set` | `{name, color?, size?}` | `points` (N x 3) | `size` in pixels |
| `file.load` | `{name}` | `data` (the file's bytes, u1) | Hands the file to the applet as if it had been dropped on it; `name` tells the format |

### Appearance and camera

| Command | Arguments | Result |
|---|---|---|
| `style.set` | any of the options below | |
| `style.get` | | all options |
| `camera.fit` | | Frames the whole scene |
| `camera.set` | any of `{target, direction, up, distance, orthographic}` | `direction` is where the camera looks; `up` only counts together with `direction`; an unknown key is an error |
| `camera.get` | | `{target, direction, up, distance, orthographic}` |
| `camera.project` | `{point}` | `{x, y, depth}`: the pixel of a world point in the main view (logical pixels, origin top-left); `depth` is in [0, 1] if the point is visible |

Style options (an unknown key is an error, and so is a value out of range):

| Option | Values |
|---|---|
| `shading` | `"plain"`, `"field"`, `"slicing"`, `"isophotes"`, `"environment"` |
| `solid`, `wireframe`, `handles` | booleans: filled triangles, edges, control points / control net |
| `color` | `[r, g, b]`, the surface colour of plain shading |
| `field` | name of the scalar field shown by `shading: "field"`: `"mean"`, `"gauss"` or one set with `mesh.setField` |
| `colormap` | `"curvature"` (blue – green – red: green at 0, or, for a field with a `floor`, blue there and green in the middle of the range) or `"viridis"` |
| `rangeMode` | `"robust"` (symmetric about 0, ignoring a fraction `cutoff` of extreme values; for a field with a `floor`, from the floor up, ignoring that fraction of the largest values), `"minmax"` or `"manual"` |
| `cutoff` | number from 0 to 0.5, for `"robust"` (default 0.05) |
| `range` | `[min, max]`, for `"manual"`; without it, a change to `"manual"` starts from the range in effect (the robust or the min – max one) |
| `isolines` | number of iso-lines across the range (0: none) |
| `banding` | how the colours follow the field: `"continuous"` (the colour map), `"quantized"` (`bands` colours of the map: colour *i* for the *i*-th of `bands` equal parts of the range, and that of the map at *i* / (`bands` − 1) of the range) or `"striped"` (white and blue in turn, `bands` pairs across the range and on beyond it: a change of colour every (max − min) / (2 `bands`)). Quantized and striped maps are not shaded by the light |
| `bands` | integer from 2 to 256, for `"quantized"` and `"striped"` (default 8) |
| `colorBar` | `true` (default) or `false`: the colours of the field with their values to the right of them, as a bar in the main view while a field is shown |
| `colorBarPlace` | where in the view the bar is: `"topLeft"`, `"left"`, `"bottomLeft"`, `"topRight"`, `"right"` or `"bottomRight"` (default) |
| `smoothing` | Laplace passes (0 to 50; 0: none) over what is estimated from the triangles of a mesh: the fields `"mean"` and `"gauss"`, and the normals of `"isophotes"` and `"environment"`. Fields attached and normals given are shown as they are |
| `slicingDirection`, `slicingScale` | `[x, y, z]` and stripes per world unit, for `"slicing"` |
| `solidMarkers` | `true`: control points as spheres, control nets and curves as cylinders; `false`: flat dots and lines |
| `pointSize`, `netWidth` | diameter of control points and width of control net edges, in pixels (clamped to 2–30 and 1–15) |
| `curveScale` | factor on the width of curves and other lines (clamped to 0.25–5) |
| `pointColor`, `netColor` | `[r, g, b]` of control points and control net edges |
| `surfaceOpacity`, `markerOpacity` | opacity in [0, 1] of surfaces, and of control points, nets and curves (1 = opaque) |

### Introspection and testing

| Command | Arguments | Result |
|---|---|---|
| `help` | `{filter?}` | `{name: description}` for every command, or for those with the text `filter` in their name; a description is text in the layout shown [above](#finding-out-what-a-command-takes) |
| `screenshot` | | array `png` (u1): the current frame as a PNG file |
| `stats` | | `{frames, objects}`: frames drawn so far, number of objects |
| `key` | `{key}` | Presses a key as on the keyboard (the applet's shortcut handler runs). Dear ImGui key names: `"M"`, `"Space"`, `"F1"`, ... |
| `edit.selection` | | `{name, index, position}` of the handle selected for dragging, or `null` |

## Adding commands to an applet

Register commands in the applet's `setup()`
([af/commands.hh](../app/include/af/commands.hh)); they appear in `help` and
work from every language without further glue:

```cpp
#include <af/af.hh>

void setup() override {
  af::commands().add("patch.setDegree", R"(Set the degree of a side.
Arguments:
  side: integer - the side, counted from 0
  degree: integer, 1 to 9
Returns:
  degree: integer - the degree it has now
Example: {"side": 2, "degree": 5})",
      [this](const af::Json& args, const af::Arrays& arrays) {
        setDegree(args.at("side"), args.at("degree"));   // a missing argument throws: reported as an error
        requestRedraw();                                  // the picture changed
        af::Reply reply;
        reply.result["degree"] = degree(args.at("side"));
        return reply;
      });
}
```

The description is what users read when they ask for help, so it follows a
fixed layout: a first sentence that says what the command does (it stands
alone in the list of commands, so keep it under 70 characters), then the
sections that apply — `Arguments:`, `Arrays:`, `Returns:`, `Returns arrays:` —
each with one line per name (`  name: kind of value - meaning`, indented by
two spaces), and `Example:` with the arguments of a typical call as JSON,
followed by ` + ` and the names of the arrays it sends, if any. The clients
turn the example into a call in their language. A heading may carry a remark
(`Arguments (all optional):`), and a section may be a sentence instead of a
list (`Returns: the number of sides.`). `appletfw.check_help(app.call("help"))`
lists what leaves the layout — an example that uses an argument the
description does not name, for instance — and the Python tests run it on the
applet they are given (`AF_DIST`).

Arrays arrive in `arrays` (`arrays.points("points")`,
`arrays.get<double>("weights")`, any numeric type is converted) and leave
through `reply.arrays.add<T>(name, values, shape)` / `addPoints`. Throw
`af::Error` to report a failure. Keep commands declarative — set this, get
that; a command that evaluates code must never be added (see
[Security](#security)).

```python
app.call("patch.setDegree", {"side": 2, "degree": 5})      # -> {"degree": 5}
```

## The wire format

One format is used wherever a command crosses a boundary in binary form: into
the WebAssembly module (`af_call`, wrapped by `Applet.callWire` in af.js) and
over the WebSocket bridge.

```
[u32 header size][u32 payload size][header: JSON, UTF-8][padding to 8][payload]
```

Sizes are little-endian. The header describes the arrays whose bytes form the
payload:

```json
{"id": 7, "cmd": "mesh.set", "args": {"name": "m"},
 "arrays": [{"name": "points", "dtype": "f8", "shape": [1600, 3]},
            {"name": "triangles", "dtype": "u4", "shape": [3042, 3]}]}
```

- `dtype` is one of `f4 f8 i1 i2 i4 i8 u1 u2 u4 u8` (kind and size in bytes).
- The payload holds the arrays in the order of their descriptors, each
  little-endian, row-major (C order), and padded with zeros to a multiple of
  8 bytes, so that every array starts aligned.
- A reply has the header `{"id": 7, "ok": true, "result": ..., "arrays": [...]}`
  or `{"id": 7, "ok": false, "error": "message"}`.
- `id` exists only on the bridge, where it pairs a reply with its request; the
  applet answers requests in the order they arrive.

On the bridge each frame is one binary WebSocket message. The applet is the
WebSocket *client* ([web/bridge.js](../web/bridge.js)); the script is the
server and tells the page its address in the page URL:

```
http://127.0.0.1:PORT/?bridge=ws://127.0.0.1:PORT2/TOKEN
```

A client for another language needs about a hundred lines: serve the applet's
directory over HTTP, accept one WebSocket, exchange frames
([script/python/appletfw/_wire.py](../script/python/appletfw/_wire.py) is the
whole format in 80 lines).

## Security

- **Commands only.** A script can do to an applet what its commands allow:
  change the scene and the view, read them back. No command evaluates code or
  reaches outside the applet, and none must be added.
- **Loopback only.** `bridge.js` connects to `ws://127.0.0.1`,
  `ws://localhost` or `ws://[::1]` and refuses every other address, with a
  visible message — a link cannot make an applet report to another machine.
- **The page proves itself to the script.** The servers started by `serve`
  listen on the loopback interface only. The WebSocket server accepts a
  connection only if its path is the random token of this session and its
  `Origin` header names the HTTP server of this session; other web pages open
  in the same browser know neither. One page at a time is connected.
- **Downloaded applets** are kept under `~/.cache/appletfw`; while
  downloading, references that point outside the applet's directory are not
  followed.
- **`?python=<url>`** runs a script automatically only if it comes from the
  applet's own site; see [above](#python-in-the-browser).
- Commands sent by `postMessage` from an embedding page are accepted from any
  origin: they can only affect the applet's own, public state.

## Limitations

- **Python in the browser runs on the main thread.** A long loop freezes the
  applet (and the page) until it ends; there is no way to interrupt it short
  of closing the tab. Do heavy computation in vectorised numpy calls, or use
  Python on your computer.
- **The bridge is local.** The script and the browser must run on the same
  computer. To script an applet on a remote machine, forward both ports
  (e.g. with `ssh -L`) so that they are loopback ports on the browser's side.
- **No reconnection.** If the page is closed or reloaded, calls fail with a
  connection error; a reloaded page reconnects, but the applet has started
  afresh and the scene has to be sent again.
- **One call at a time.** The applet answers in order; calls from several
  threads are queued. A command that takes long blocks the others.
- **A published (https) applet is not bridged directly.** Whether an
  `https://` page may open `ws://127.0.0.1` depends on the browser (mixed
  content rules, local-network permission prompts). `serve` avoids the
  question: the browser gets a local copy from `http://127.0.0.1`, which may
  always talk to a loopback WebSocket. This path is verified in Chrome; other
  browsers are expected to behave the same but have not been tested.
- **64-bit integers in JavaScript** are `BigInt64Array` / `BigUint64Array`;
  Python and Julia need no special care.
- The Pyodide console needs network access to the jsDelivr CDN.

## Testing

Each client has an end-to-end test that drives a built applet in headless
Chrome (set `CHROME` if it is not in a standard place); `AF_DIST` names the
applet, by default `build/web/dist/hello`:

```sh
# Python (once: pip install -e "script/python[test]")
AF_DIST=build/web/dist/hello python -m pytest script/python

# Julia
AF_DIST=$PWD/build/web/dist/hello julia --project=script/julia/AppletBridge -e 'using Pkg; Pkg.test()'

# Browser side: bridge refusal, the Python console (needs the network), embedding
# (once: cd tools && npm install)
node tools/test-web.mjs build/web/dist/hello [bridge] [python] [embed]
```

These three are run by hand: the continuous integration runs the unit tests
and starts the applet's page, but neither the clients' tests nor
`test-web.mjs`. The clients' tests skip themselves if the applet has not been
built or Chrome is not found.
