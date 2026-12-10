# Run by tools/test-web.mjs in the applet's Python console (?python=pyodide_test.py).
# Exercises appletfw inside Pyodide and leaves the outcome in `window.afPythonTest`.
import json

import js
import numpy as np

import appletfw

checks = {}
try:
    # A bumpy 20 x 20 grid with its height as a scalar field.
    n = 20
    x, y = np.meshgrid(np.linspace(-1, 1, n), np.linspace(-1, 1, n), indexing="ij")
    z = 0.3 * np.sin(3 * x) * np.cos(3 * y)
    points = np.column_stack([x.ravel(), y.ravel(), z.ravel()])
    i, j = np.meshgrid(np.arange(n - 1), np.arange(n - 1), indexing="ij")
    a = (i * n + j).ravel()
    triangles = np.concatenate([np.column_stack([a, a + n, a + 1]), np.column_stack([a + 1, a + n, a + n + 1])])

    checks["app is predefined"] = isinstance(app, appletfw.Applet)  # noqa: F821 (set by the console)
    app.call("scene.clear")
    app.set_mesh("grid", points, triangles)  # triangles are int64: BigInt64Array on the way
    points_back, triangles_back = app.get_mesh("grid")
    checks["points round trip"] = points_back.dtype == np.float64 and np.array_equal(points_back, points)
    checks["triangles round trip"] = (triangles_back.shape == triangles.shape
                                      and np.array_equal(triangles_back, triangles))
    app.set_mesh("grid", points.astype(np.float32), triangles.astype(np.uint16))  # other dtypes
    checks["dtype conversion"] = np.allclose(app.get_mesh("grid")[0], points, atol=1e-6)

    app.set_field("grid", "height", z.ravel())
    checks["field round trip"] = np.array_equal(app.get_field("grid", "height"), z.ravel())
    style = app.style(shading="field", field="height")
    checks["style"] = style["shading"] == "field" and style["field"] == "height"
    checks["json result"] = app.call("scene.list")[0]["name"] == "grid"
    app.fit()
    png = app.screenshot()
    checks["screenshot"] = png[:8] == b"\x89PNG\r\n\x1a\n" and len(png) > 10_000

    try:
        app.call("no.such.command")
        checks["error path"] = False
    except appletfw.CommandError as error:
        checks["error path"] = "unknown command" in str(error)
except Exception as error:  # report rather than only print: the driver reads the result
    checks["no exception"] = False
    checks["exception"] = repr(error)
    raise
finally:
    js.window.afPythonTest = json.dumps(checks)
    print("pyodide test:", checks)
