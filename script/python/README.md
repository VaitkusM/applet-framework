# appletfw

Drive an [applet-framework](https://github.com/VaitkusM/applet-framework)
applet — a WebAssembly geometry viewer running in your browser — from Python,
with numpy arrays as the data.

```sh
pip install ./script/python            # from a checkout of applet-framework
```

```python
import appletfw, numpy as np

app = appletfw.serve("https://vaitkusm.github.io/applet-simple3d/")  # opens your browser
V = np.array([[0, 0, 0], [1, 0, 0], [0, 1, 0], [0, 0, 1]], dtype=float)
F = np.array([[0, 2, 1], [0, 1, 3], [0, 3, 2], [1, 2, 3]])           # 0-based, counter-clockwise
app.set_mesh("tet", V, F)
app.set_field("tet", "height", V[:, 2])
app.style(shading="field", field="height", wireframe=True)
app.fit()
open("tet.png", "wb").write(app.screenshot())
```

`serve` takes the URL of a published applet (downloaded once into
`~/.cache/appletfw`) or the directory of a built one
(`build/web/dist/<name>`). It serves the applet to a browser on this computer
and returns once the page has connected back over a local WebSocket.

## Interface

```python
app = appletfw.serve(source, *, open_browser=True, timeout=30.0, refresh=False)
app = appletfw.connect()                      # inside the browser (Pyodide): the applet on this page

app.call(name, args=None, *, return_arrays=False, **arrays)
    # app.call("style.set", {"shading": "isophotes"})                         -> result
    # app.call("mesh.set", {"name": "m"}, points=V, triangles=F)              -> result (None)
    # result, arrays = app.call("mesh.get", {"name": "m"}, return_arrays=True)

app.set_mesh(name, points, triangles)         # (N, 3) floats, (M, 3) 0-based indices
points, triangles = app.get_mesh(name)        # float64, uint32
app.set_field(name, field, values)            # one scalar per vertex
values = app.get_field(name, field)           # also the built-in "mean" / "gauss" curvature
app.set_lines(name, points, closed=False, color=None, width=None)    # a polyline
app.set_lines(name, segments=pairs)           # (2N, 3): N separate segments
app.set_points(name, points, color=None, size=None)
app.style(**options)                          # set display options; returns all of them
app.fit()                                     # frame the scene
png = app.screenshot()                        # bytes of a PNG file
app.help()                                    # how commands are called, and the list of them
app.help("mesh.set")                          # one command: arguments, arrays, result, an example
app.close()                                   # or:  with appletfw.serve(...) as app:
```

A command that the applet rejects raises `appletfw.CommandError`; a closed
page raises `ConnectionError`. Calls are synchronous and can be made from any
thread, a REPL or a Jupyter notebook. All commands, the wire format and the
security model are described in
[docs/scripting.md](../../docs/scripting.md).

The same package runs inside the applet's page: open an applet with `?python`
appended to its address for a Python console (Pyodide) in which
`app = appletfw.connect()` is already done.

## Layout

| File | |
|---|---|
| `appletfw/_applet.py` | `Applet`: `call` and the convenience methods; independent of the transport |
| `appletfw/_wire.py` | The binary frame format and the numpy conversions |
| `appletfw/_transport_ws.py` | `serve`: local HTTP + WebSocket servers (CPython) |
| `appletfw/_transport_js.py` | `connect`: direct calls to `window.af` (Pyodide) |

Dependencies: numpy, and [websockets](https://websockets.readthedocs.io)
(pure Python) for `serve`. Python 3.9 or later.

## Tests

```sh
pip install -e "script/python[test]"
AF_DIST=build/web/dist/hello python -m pytest script/python
```

`tests/test_wire.py` needs nothing else; `tests/test_browser.py` drives the
built applet in `AF_DIST` in headless Chrome (`CHROME` overrides its location)
and is skipped without one. The Pyodide transport is tested by
`node tools/test-web.mjs <dist> python`.
