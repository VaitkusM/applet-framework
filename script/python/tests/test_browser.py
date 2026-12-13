"""End to end: a real applet in headless Chrome, driven over the bridge."""

import functools
import http.server
import struct
import threading

import numpy as np
import pytest

import appletfw


def height_field(n=40):
    """A bumpy n x n grid: points, triangles (0-based) and the height of each point."""
    x, y = np.meshgrid(np.linspace(-1, 1, n), np.linspace(-1, 1, n), indexing="ij")
    z = 0.3 * np.sin(3 * x) * np.cos(3 * y)
    points = np.column_stack([x.ravel(), y.ravel(), z.ravel()])
    i, j = np.meshgrid(np.arange(n - 1), np.arange(n - 1), indexing="ij")
    a = (i * n + j).ravel()
    triangles = np.concatenate([np.column_stack([a, a + n, a + 1]), np.column_stack([a + 1, a + n, a + n + 1])])
    return points, triangles, z.ravel()


def png_size(png: bytes):
    """(width, height) of a PNG file; fails if it is not one."""
    assert png[:8] == b"\x89PNG\r\n\x1a\n" and png[12:16] == b"IHDR"
    return struct.unpack(">II", png[16:24])


def test_help_lists_the_commands(app, capsys):
    commands = app.call("help")
    assert {"mesh.set", "mesh.get", "style.set", "screenshot"} <= set(commands)
    app.help()
    out = capsys.readouterr().out
    # A name on its own line, the description under it, indented and wrapped.
    assert "\nmesh.set\n    Add or replace" in out
    assert all(len(line) <= 78 for line in out.splitlines())
    assert "\n\nmesh." in out  # a blank line before a group of names
    app.help("camera")
    out = capsys.readouterr().out
    assert "camera.fit" in out and "mesh.set" not in out
    app.help("nothing-like-this")
    assert "No command" in capsys.readouterr().out


def test_mesh_round_trip(app):
    points, triangles, _ = height_field()
    app.set_mesh("m", points, triangles)
    points_back, triangles_back = app.get_mesh("m")
    assert points_back.dtype == np.float64 and points_back.shape == points.shape
    assert np.array_equal(points_back, points)
    assert triangles_back.shape == triangles.shape and np.array_equal(triangles_back, triangles)
    assert "m" in [entry["name"] for entry in app.call("scene.list")]


def test_field_style_and_screenshot(app):
    points, triangles, height = height_field()
    app.call("scene.clear")
    empty = app.screenshot()

    app.set_mesh("m", points, triangles)
    app.set_field("m", "height", height)
    assert np.array_equal(app.get_field("m", "height"), height)
    style = app.style(shading="field", field="height", wireframe=True)
    assert (style["shading"], style["field"], style["wireframe"]) == ("field", "height", True)
    app.set_lines("edge", points[:40], color=(1, 0, 0), width=3)
    app.set_points("corners", points[[0, 39, -40, -1]], size=10)
    app.fit()
    shot = app.screenshot()

    width, height_px = png_size(shot)
    assert width >= 800 and height_px >= 600
    # Not a blank frame: the coloured mesh makes the image differ from the
    # empty scene and compress far worse.
    assert shot != empty and len(shot) > 2 * len(empty) and len(shot) > 20_000


def test_errors_raise_command_error(app):
    with pytest.raises(appletfw.CommandError, match="unknown command"):
        app.call("no.such.command")
    with pytest.raises(appletfw.CommandError, match="no such object"):
        app.get_mesh("missing")
    with pytest.raises(appletfw.CommandError, match="unknown style option"):
        app.style(shadng="field")
    assert app.call("stats")["objects"] >= 0  # the applet still answers


def test_serve_from_url(dist, open_headless, tmp_path, monkeypatch):
    """An applet published on a web server is downloaded once and served locally."""
    class Quiet(http.server.SimpleHTTPRequestHandler):
        def log_message(self, *args):
            pass

    site = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Quiet, directory=str(dist)))
    threading.Thread(target=site.serve_forever, daemon=True).start()
    monkeypatch.setenv("XDG_CACHE_HOME", str(tmp_path))
    try:
        with appletfw.serve(f"http://127.0.0.1:{site.server_port}/", open_browser=open_headless, timeout=60) as app:
            assert "mesh.set" in app.call("help")
    finally:
        site.shutdown()
    (copy,) = (tmp_path / "appletfw").iterdir()
    assert {"index.html", "af.js", "bridge.js"} <= {file.name for file in copy.iterdir()}
