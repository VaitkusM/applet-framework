"""Fixtures for the end-to-end tests: a built applet in headless Chrome.

    AF_DIST=build/web/dist/hello pytest script/python

`AF_DIST` is the applet's dist directory (default: the framework's own
build/web/dist/hello); `CHROME` overrides where Chrome is looked for.  The
tests that need a browser are skipped if either is missing.
"""

import atexit
import os
import signal
import subprocess
import sys
import tempfile
from pathlib import Path

import pytest

import appletfw

REPOSITORY = Path(__file__).resolve().parents[3]
CHROME_CANDIDATES = [
    os.environ.get("CHROME"),
    "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome",
    "/usr/bin/google-chrome", "/usr/bin/chromium", "/usr/bin/chromium-browser",
    "C:/Program Files/Google/Chrome/Application/chrome.exe",
]


@pytest.fixture(scope="session")
def dist():
    """The directory of the applet under test."""
    path = Path(os.environ.get("AF_DIST") or REPOSITORY / "build/web/dist/hello")
    if not (path / "bridge.js").is_file():
        pytest.skip(f"no built applet in {path} (set AF_DIST)")
    return path


@pytest.fixture(scope="session")
def open_headless():
    """A function for serve(open_browser=...) that shows the page in headless Chrome."""
    chrome = next((c for c in CHROME_CANDIDATES if c and Path(c).is_file()), None)
    if chrome is None:
        pytest.skip("Chrome not found (set CHROME)")
    running = []  # (its profile directory, process)

    def close():
        while running:
            profile, process = running.pop()
            process.terminate()
            process.wait()
            profile.cleanup()

    # Also when the session ends without the teardown below (an interrupt
    # during collection, an error in a hook): no browser is left behind.
    # Being terminated counts: by default that skips atexit.
    atexit.register(close)
    if signal.getsignal(signal.SIGTERM) is signal.SIG_DFL:
        signal.signal(signal.SIGTERM, lambda *_: sys.exit(143))

    def open_page(url):
        # A profile of its own makes every call start a separate browser.
        profile = tempfile.TemporaryDirectory()
        command = [chrome, "--headless=new", "--window-size=1024,768", f"--user-data-dir={profile.name}",
                   "--no-first-run", "--no-sandbox",
                   # Software GL where there is no GPU (CI); harmless elsewhere.
                   "--enable-unsafe-swiftshader", "--ignore-gpu-blocklist", url]
        if os.path.exists("/bin/sh"):
            # Chrome leaves when its debugging pipe (descriptor 3) is closed.
            # That pipe is made the one from this process, so that Chrome
            # goes when the tests do, however they end — a kill included.
            command = ["/bin/sh", "-c", 'exec "$0" "$@" 3<&0 4>/dev/null', *command[:1],
                       "--remote-debugging-pipe", *command[1:]]
        running.append((profile, subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.DEVNULL,
                                                  stderr=subprocess.DEVNULL)))

    yield open_page
    close()


@pytest.fixture(scope="session")
def app(dist, open_headless):
    """The applet, running in headless Chrome."""
    with appletfw.serve(dist, open_browser=open_headless, timeout=60) as applet:
        yield applet
