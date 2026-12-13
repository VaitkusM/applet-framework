"""appletfw — drive an applet-framework applet from Python.

An applet is a small WebAssembly program showing geometry in a browser; every
applet understands *commands* (``mesh.set``, ``style.set``, ``screenshot``,
...).  This package sends them, with numpy arrays as the bulk data::

    import appletfw, numpy as np
    app = appletfw.serve("https://vaitkusm.github.io/applet-simple3d/")
    app.set_mesh("tri", np.eye(3), [[0, 1, 2]])
    app.fit()

There are two ways to reach an applet, with the same `Applet` interface:

* `serve` — from a normal Python process: serves the applet to a browser on
  this computer and talks to it over a local WebSocket.
* `connect` — from Python running *inside* the applet's page (Pyodide, the
  ``?python`` console): direct calls, no network.

See docs/scripting.md of applet-framework for the commands.
"""

from ._applet import Applet, CommandError
from ._help import check_help, format_help

__all__ = ["Applet", "CommandError", "check_help", "connect", "format_help", "serve"]
__version__ = "0.1.0"


def serve(source, *, open_browser=True, timeout=30.0, refresh=False) -> Applet:
    """Show an applet in a browser on this computer and return a handle to it.

    `source` is a directory holding a built applet (``build/web/dist/<name>``)
    or the URL of a published one, e.g. a GitHub Pages address.  A published
    applet is downloaded once into ``~/.cache/appletfw`` and served from
    there (``refresh=True`` downloads it again), so the page and the script
    always talk over plain local HTTP — which works in every browser, whereas
    an https page may not connect to a local server.

    `open_browser` says how the page gets opened: True uses the default
    browser; False only prints the address; a function is called with the
    address (tests pass one that starts a headless browser).

    Blocks until the applet has connected; raises TimeoutError after
    `timeout` seconds.  Needs the ``websockets`` package.
    """
    from ._transport_ws import WebSocketTransport  # imported here: not available in Pyodide

    return Applet(WebSocketTransport(source, open_browser=open_browser, timeout=timeout, refresh=refresh))


def connect() -> Applet:
    """The applet on the current page, for Python running in the browser
    (Pyodide).  In the ``?python`` console this has already been done:
    the result is the variable ``app``."""
    from ._transport_js import JsTransport  # imported here: needs Pyodide's `js` module

    return Applet(JsTransport())
