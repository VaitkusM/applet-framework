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
    from appletfw._applet import format_help

    commands = {
        "patch.show": "Switch what is drawn: any of {ribbonNets, ribbonSurfaces, templateOverlay: "
        "none|mat|previousDepth|base, a-very-long-hyphenated-option-name, tab: patch|ribbons|inspect|view}.",
        "camera.fit": "Frames the whole scene",
        "camera.set": "Set any of {target, direction}",
        "help": "List all commands",
    }
    text = format_help(commands, width=50)
    lines = text.splitlines()
    # Sorted, each name on its own line, groups separated by a blank line.
    assert lines[:5] == ["camera.fit", "    Frames the whole scene", "camera.set", "    Set any of {target, direction}", ""]
    assert lines[5:7] == ["help", "    List all commands"]
    assert lines[8] == "patch.show"
    body = lines[9:-3]
    assert len(body) > 2 and all(line.startswith("    ") and len(line) <= 50 for line in body)
    # Words are not cut: choices and hyphenated names stay whole.
    assert any("none|mat|previousDepth|base," in line for line in body)
    assert any("a-very-long-hyphenated-option-name," in line for line in body)
    assert " ".join(line.strip() for line in body) == commands["patch.show"]
    assert lines[-2].startswith("4 commands.") and lines[-3] == ""
    # A pattern selects by name, whatever the case.
    assert format_help(commands, "CAMERA").splitlines() == lines[:4]
    assert format_help(commands, "zzz").startswith("No command has 'zzz'")
