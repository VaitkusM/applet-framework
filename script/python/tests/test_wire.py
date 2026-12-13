"""The wire format and the WebSocket transport, without a browser: a few
lines of Python play the applet's part."""

import threading
import time

import numpy as np
import pytest
from websockets.exceptions import InvalidStatus
from websockets.sync.client import connect

import appletfw
from appletfw import _wire


def test_frame_round_trip():
    arrays = {
        "points": np.arange(12, dtype=np.float64).reshape(4, 3),
        "odd": np.array([1, 2, 3], dtype=np.uint8),        # exercises the padding
        "empty": np.zeros((0, 3), dtype=np.int32),
        "big_endian": np.array([1.5, -2.5], dtype=">f4"),  # sent little-endian
        "flags": np.array([True, False]),                  # sent as u1
    }
    frame = _wire.encode_frame({"id": 7, "cmd": "x", "args": {"a": 1}}, arrays)
    assert len(frame) % 8 == 0
    header, decoded = _wire.decode_frame(frame)
    assert (header["id"], header["cmd"], header["args"]) == (7, "x", {"a": 1})
    assert [d["dtype"] for d in header["arrays"]] == ["f8", "u1", "i4", "f4", "u1"]
    assert list(decoded) == list(arrays)
    for name, array in arrays.items():
        assert decoded[name].shape == array.shape
        assert np.array_equal(decoded[name], array)
    assert decoded["points"].flags.writeable


@pytest.mark.parametrize("values", [np.zeros(2, dtype=complex), np.zeros(2, dtype=np.float16), ["a"]])
def test_unsupported_dtypes_are_rejected(values):
    with pytest.raises(TypeError):
        _wire.encode_frame({}, {"x": values})


def fake_applet(url, origin):
    """Connect like bridge.js does and answer two kinds of command."""
    with connect(url, origin=origin, max_size=None) as socket:
        for message in socket:
            header, arrays = _wire.decode_frame(message)
            if header["cmd"] == "echo":
                reply = _wire.encode_frame({"id": header["id"], "ok": True, "result": header["args"]}, arrays)
            else:
                reply = _wire.encode_frame({"id": header["id"], "ok": False, "error": "unknown command"}, {})
            socket.send(reply)


@pytest.fixture
def served(tmp_path):
    """An Applet whose other end is `fake_applet`, plus the bridge address and origin."""
    (tmp_path / "index.html").write_text("<!doctype html>")
    found = {}

    def open_page(url):
        found["origin"], found["bridge"] = url.split("/?bridge=")
        threading.Thread(target=fake_applet, args=(found["bridge"], found["origin"]), daemon=True).start()

    with appletfw.serve(tmp_path, open_browser=open_page, timeout=10) as app:
        yield app, found["bridge"], found["origin"]


def test_call_over_websocket(served):
    app, _, _ = served
    points = np.random.default_rng(0).random((1000, 3))
    result, arrays = app.call("echo", {"name": "m"}, return_arrays=True, points=points)
    assert result == {"name": "m"}
    assert np.array_equal(arrays["points"], points)
    assert app.call("echo") == {}
    with pytest.raises(appletfw.CommandError, match="nope: unknown command"):
        app.call("nope")


def test_calls_from_several_threads(served):
    app, _, _ = served
    results = []
    threads = [threading.Thread(target=lambda i=i: results.append(app.call("echo", {"i": i})["i"]))
               for i in range(20)]
    for thread in threads:
        thread.start()
    for thread in threads:
        thread.join()
    assert sorted(results) == list(range(20))


def test_strangers_are_refused(served):
    _, bridge, origin = served
    with pytest.raises(InvalidStatus):  # wrong token
        connect(bridge.rsplit("/", 1)[0] + "/guess", origin=origin)
    with pytest.raises(InvalidStatus):  # another web page
        connect(bridge, origin="https://example.com")
    with pytest.raises(InvalidStatus):  # not a web page at all
        connect(bridge)


def test_disconnect_and_reload(tmp_path):
    (tmp_path / "index.html").write_text("<!doctype html>")
    found = {}

    def open_page(url):
        found["origin"], found["bridge"] = url.split("/?bridge=")
        with connect(found["bridge"], origin=found["origin"]):
            pass  # connect, then leave at once: a page that was closed

    with appletfw.serve(tmp_path, open_browser=open_page, timeout=10) as app:
        with pytest.raises(ConnectionError):
            app.call("echo")
        # The page comes back (a reload): calls work again.
        threading.Thread(target=fake_applet, args=(found["bridge"], found["origin"]), daemon=True).start()
        for _ in range(100):
            try:
                assert app.call("echo", {"again": True}) == {"again": True}
                break
            except ConnectionError:
                time.sleep(0.05)
        else:
            pytest.fail("the applet did not reconnect")


def test_serve_times_out_helpfully(tmp_path):
    (tmp_path / "index.html").write_text("<!doctype html>")
    with pytest.raises(TimeoutError, match="bridge=ws://127.0.0.1"):
        appletfw.serve(tmp_path, open_browser=lambda url: None, timeout=0.2)
    with pytest.raises(FileNotFoundError):
        appletfw.serve(tmp_path / "missing", open_browser=False)


def test_help_is_formatted_for_reading():
    from appletfw import check_help, format_help
    from appletfw._help import format_command, parse, summary

    commands = {
        "mesh.set": "Add a triangle mesh to the scene. An object of the same name is replaced.\n"
        "Arguments:\n  name: string - what to call it\n  color: [r, g, b], optional - each from 0 to 1\n"
        "Arrays:\n  points: N x 3 numbers - the vertices\n  triangles: M x 3 integers - the rows of the vertices\n"
        'Example: {"name": "m", "color": [1, 0, 0.5]} + points, triangles',
        "mesh.get": "Get a mesh.\nArguments:\n  name: string - the mesh\n"
        "Returns arrays:\n  points: N x 3 numbers - the vertices\n  triangles: M x 3 integers\n"
        'Example: {"name": "m"}',
        "camera.get": "Get the camera.\nReturns:\n  target, direction, up: [x, y, z]\n  distance: number",
        "camera.fit": "Frame the whole scene.",
        "patch.show": "Switch what is drawn.\nArguments (all optional):\n"
        "  templateOverlay: none|mat|previousDepth|base or a-very-long-hyphenated-option-name, whichever fits the "
        "purpose of the picture best\n  on: true or false\n"
        'Example: {"on": true, "templateOverlay": null}',
    }
    assert check_help(commands) == []

    parsed = parse(commands["mesh.set"])
    assert [s["kind"] for s in parsed["sections"]] == ["Arguments", "Arrays"]
    assert parsed["sections"][0]["items"][1] == (["color"], "[r, g, b], optional - each from 0 to 1")
    assert parsed["examples"] == [{"args": {"name": "m", "color": [1, 0, 0.5]}, "arrays": ["points", "triangles"],
                                   "source": '{"name": "m", "color": [1, 0, 0.5]} + points, triangles'}]
    assert parse(commands["camera.get"])["sections"][0]["items"][0] == (["target", "direction", "up"], "[x, y, z]")
    assert summary(commands["mesh.set"]) == "Add a triangle mesh to the scene."

    # One command in full: the sections with their items in a column, the example as a Python call.
    assert format_command("mesh.set", commands["mesh.set"], width=60).splitlines() == [
        "mesh.set",
        "    Add a triangle mesh to the scene. An object of the same",
        "    name is replaced.",
        "    Arguments:",
        "      name   string - what to call it",
        "      color  [r, g, b], optional - each from 0 to 1",
        "    Arrays:",
        "      points     N x 3 numbers - the vertices",
        "      triangles  M x 3 integers - the rows of the vertices",
        "    Example:",
        '      app.call("mesh.set", {"name": "m", "color": [1, 0, 0.5]}, points=points, triangles=triangles)',
    ]
    # What comes back shapes the call: arrays, a result, or neither; no arguments, no dict.
    assert format_command("mesh.get", commands["mesh.get"]).splitlines()[-4:] == [
        "    Example:",
        '      result, arrays = app.call("mesh.get", {"name": "m"}, return_arrays=True)',
        '      points = arrays["points"]',
        '      triangles = arrays["triangles"]',
    ]
    assert format_command("camera.get", commands["camera.get"]).splitlines()[-2:] == [
        "    Example:", '      result = app.call("camera.get")']
    assert format_command("camera.fit", commands["camera.fit"]).splitlines() == [
        "camera.fit", "    Frame the whole scene.", "    Example:", '      app.call("camera.fit")']
    # Wrapped without cutting words; JSON values as Python's.
    show = format_command("patch.show", commands["patch.show"], width=64).splitlines()
    assert all(len(line) <= 64 for line in show[:-1]) and len(show) > 8
    assert any("none|mat|previousDepth|base" in line for line in show)
    assert any("a-very-long-hyphenated-option-name," in line for line in show)
    assert show[-1] == '      app.call("patch.show", {"on": True, "templateOverlay": None})'

    # help(): how to call, then a line per command, grouped.
    text = format_help(commands)
    assert text.startswith("How to call a command") and 'app.call("mesh.set", {"name": "m"}, points=P' in text
    index = text[text.index("\nCommands\n"):].splitlines()
    assert index[3:6] == ["    camera.fit  Frame the whole scene.", "    camera.get  Get the camera.", ""]
    assert index[6] == "    mesh.get    Get a mesh."
    assert "5 commands." in text
    # help(name): that command; help(text): all with it in the name, whatever the case.
    assert format_help(commands, "mesh.get").startswith("mesh.get\n") and "mesh.set\n" not in format_help(commands, "mesh.get")
    both = format_help(commands, "MESH")
    assert "mesh.get\n" in both and "mesh.set\n" in both and "camera" not in both.split("help()")[0]
    assert format_help(commands, "zzz").startswith("No command has 'zzz'")


def test_descriptions_that_leave_the_layout_are_reported():
    from appletfw import check_help

    assert check_help({"a": "Arguments:\n  x: number\nExample: {\"x\": 1}"}) == ["a: does not say what it does"]
    assert check_help({"a": "Does it.\nArguments:\n  x: number"}) == ["a: takes arguments or arrays but gives no example"]
    assert check_help({"a": "Does it.\nArguments:\n  x: number\nExample: {x: 1}"}) == [
        "a: the example is not a JSON object: {x: 1}"]
    assert check_help({"a": "Does it.\nArguments:\n  x: number\nExample: {\"y\": 1} + points"}) == [
        "a: the example uses the argument 'y', which is not described",
        "a: the example sends the array 'points', which is not described"]
    assert check_help({"a": "Does it.\nReturns:"}) == ["a: the section 'Returns' is empty"]
    assert check_help({"a": "Does it.", "b": "Does it.\nReturns: a number."}) == []
