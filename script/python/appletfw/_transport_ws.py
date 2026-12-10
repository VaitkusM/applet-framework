"""Transport for a normal Python process: the applet runs in a browser on
this computer and connects back over a WebSocket.

Two loopback servers are started.  An HTTP server delivers the applet's
static files; a WebSocket server waits for the applet, which is told its
address through the page URL::

    http://127.0.0.1:<port>/?bridge=ws://127.0.0.1:<port2>/<token>

Only a page from our own HTTP server (checked with the ``Origin`` header)
that knows the random token is accepted, so other web pages open in the same
browser cannot reach the bridge.

The ``websockets`` package provides the protocol.  It is pure Python without
dependencies of its own, and its threaded server suits synchronous calls;
writing the RFC 6455 framing by hand would save the dependency but add some
150 lines that have to get fragmentation, control frames and the closing
handshake right.
"""

from __future__ import annotations

import functools
import hashlib
import hmac
import http
import http.server
import os
import queue
import re
import secrets
import shutil
import tempfile
import threading
import urllib.error
import urllib.parse
import urllib.request
import webbrowser
from pathlib import Path

from websockets.exceptions import ConnectionClosed
from websockets.sync.server import serve as serve_websocket

from . import _wire
from ._applet import CommandError


class WebSocketTransport:
    """Serves an applet to a local browser and runs commands in it.

    See `appletfw.serve` for the arguments.
    """

    def __init__(self, source, *, open_browser=True, timeout=30.0, refresh=False):
        root = _bundle(str(source), refresh)
        self._token = secrets.token_urlsafe(16)
        self._lock = threading.Lock()         # one call at a time
        self._link = None                     # (connection, queue of its messages) while an applet is connected
        self._connected = threading.Event()
        self._request = 0                     # id of the last request
        self._closed = False

        self._http = http.server.ThreadingHTTPServer(
            ("127.0.0.1", 0), functools.partial(_FileHandler, directory=str(root)))
        origin = f"http://127.0.0.1:{self._http.server_port}"
        self._ws = serve_websocket(
            self._serve_applet, "127.0.0.1", 0,
            origins=[origin], process_request=self._check_token,
            max_size=None,       # meshes are large
            compression=None,    # nothing to gain on loopback
            ping_interval=None)  # a busy or throttled page must not be dropped
        ws_port = self._ws.socket.getsockname()[1]
        #: The address of the page that connects to this transport.
        self.url = f"{origin}/?bridge=ws://127.0.0.1:{ws_port}/{self._token}"

        for server in (self._http, self._ws):
            threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            if callable(open_browser):
                open_browser(self.url)
            elif open_browser:
                webbrowser.open(self.url)
            else:
                print(f"appletfw: open {self.url}")
            if not self._connected.wait(timeout):
                raise TimeoutError(
                    f"no applet connected within {timeout:g} s.  Is a browser showing {self.url} ?  "
                    "Its lower right corner says what the bridge is doing.")
        except BaseException:
            self.close()
            raise

    def call(self, name, args, arrays):
        """Send a command and wait for its reply: ``(result, arrays)``.

        Waits as long as the command takes; closing the page ends the wait
        with a ConnectionError.
        """
        with self._lock:
            link = self._link
            if link is None:
                raise ConnectionError("the applet is not connected (was its page closed or reloaded?)")
            connection, messages = link
            self._request += 1
            try:
                connection.send(_wire.encode_frame({"id": self._request, "cmd": name, "args": args}, arrays))
            except ConnectionClosed:
                raise ConnectionError("the applet has just disconnected") from None
            while True:
                message = messages.get()
                if message is None:
                    raise ConnectionError(f"the applet disconnected before answering '{name}'")
                header, reply_arrays = _wire.decode_frame(message)
                # Skip the answer to an earlier call that was interrupted (Ctrl-C).
                if header.get("id") == self._request:
                    break
        if not header["ok"]:
            raise CommandError(f"{name}: {header['error']}")
        return header.get("result"), reply_arrays

    def close(self):
        """Disconnect the applet and stop both servers.  May be called twice."""
        if self._closed:
            return
        self._closed = True
        link = self._link
        if link is not None:
            link[0].close(reason="the script closed the connection")
        for server in (self._ws, self._http):
            server.shutdown()
        self._http.server_close()

    # --- WebSocket server side (runs in the server's threads) -------------------------

    def _check_token(self, connection, request):
        """Refuse a connection whose path is not the token (HTTP 403)."""
        if not hmac.compare_digest(request.path.encode(), b"/" + self._token.encode()):
            return connection.respond(http.HTTPStatus.FORBIDDEN, "wrong token\n")
        return None

    def _serve_applet(self, connection):
        """Handle one connection: hand its messages to `call` until it closes."""
        messages = queue.Queue()
        with self._lock:
            if self._link is not None:
                connection.close(1008, "another page is already connected")
                return
            self._link = (connection, messages)
        self._connected.set()
        try:
            for message in connection:
                messages.put(message)
        finally:
            # No lock: a call that is waiting for this connection holds it.
            self._link = None
            messages.put(None)


class _FileHandler(http.server.SimpleHTTPRequestHandler):
    """Static files, with the two things a WebAssembly page needs."""

    # Browsers refuse modules and streaming compilation under any other type,
    # and the system's type table is not reliable (notably on Windows).
    extensions_map = {
        **http.server.SimpleHTTPRequestHandler.extensions_map,
        ".js": "text/javascript", ".mjs": "text/javascript", ".wasm": "application/wasm",
    }

    def end_headers(self):
        # The next serve() may be for a rebuilt applet, or a different one on the same port.
        self.send_header("Cache-Control", "no-store")
        super().end_headers()

    def log_message(self, format, *args):
        pass  # keep the console (or notebook) of the script clean


# --- finding the applet's files -------------------------------------------------------

def _bundle(source: str, refresh: bool) -> Path:
    """The directory to serve for `source`: a local directory itself, a URL's
    downloaded copy."""
    if not re.match(r"https?://", source):
        root = Path(source).expanduser()
        if not (root / "index.html").is_file():
            raise FileNotFoundError(f"{root} is not a built applet (no index.html in it)")
        return root

    base = source.split("?")[0].split("#")[0]
    base = base[: -len("index.html")] if base.endswith("index.html") else base.rstrip("/") + "/"
    cache_home = Path(os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache")
    root = cache_home / "appletfw" / hashlib.sha256(base.encode()).hexdigest()[:16]
    if refresh or not root.exists():
        # Download next to the final place and rename: an interrupted download
        # must not be mistaken for a complete copy.
        root.parent.mkdir(parents=True, exist_ok=True)
        scratch = Path(tempfile.mkdtemp(dir=root.parent))
        try:
            _download(base, scratch)
            shutil.rmtree(root, ignore_errors=True)
            scratch.rename(root)
        except BaseException:
            shutil.rmtree(scratch, ignore_errors=True)
            raise
    return root


def _download(base: str, directory: Path):
    """Download the applet at the URL `base` (ending in "/") into `directory`:
    its page, the files that page refers to, and the compiled module."""
    index = _fetch(base, "index.html", directory).decode("utf-8", "replace")
    started = re.search(r"startApplet\(\s*['\"]([^'\"]+)['\"]", index)
    if not started:
        raise ValueError(f"{base} does not look like an applet-framework applet")
    name = started.group(1)
    # What the page itself refers to (scripts, style sheets, module imports) ...
    for reference in re.findall(r"""(?:src|href)=["']([^"']+)|from\s+["']([^"']+)""", index):
        _fetch(base, reference[0] or reference[1], directory, required=False)
    # ... and what af.js loads once it runs.
    for file in ("af.js", "bridge.js", f"{name}.js", f"{name}.wasm"):
        _fetch(base, file, directory)
    _fetch(base, f"{name}.data", directory, required=False)  # only applets with a data directory


def _fetch(base: str, reference: str, directory: Path, required=True) -> bytes:
    """Download `reference`, relative to `base`, to the same place under
    `directory` and return its content.  References that leave the applet's
    directory are skipped, as are missing files unless `required`."""
    url = urllib.parse.urljoin(base, reference).split("#")[0].split("?")[0]
    target = (directory / url[len(base):]).resolve() if url.startswith(base) else None
    # The reference comes from a web page: never let it write outside `directory`.
    if target is None or directory.resolve() not in target.parents:
        return b""
    try:
        with urllib.request.urlopen(url, timeout=60) as response:
            content = response.read()
    except urllib.error.HTTPError as error:
        if required or error.code != 404:
            raise RuntimeError(f"cannot download {url}: {error}") from error
        return b""
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(content)
    return content
