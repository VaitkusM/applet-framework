"""Transport for Python inside the browser (Pyodide): the applet is the
JavaScript object ``window.af`` (see web/af.js) on the same page.

Arrays cross the Python / JavaScript boundary with one copy each way; af.js
then copies them into and out of the applet's own memory, so nothing here
ever refers to memory that a later call could move.
"""

from __future__ import annotations

import js  # provided by Pyodide
import numpy as np
from pyodide.ffi import JsException, to_js

from . import _wire
from ._applet import CommandError


class JsTransport:
    """Runs commands in the applet on this page."""

    def __init__(self):
        if not hasattr(js, "af"):
            raise ConnectionError("no applet on this page (window.af is not set)")

    def call(self, name, args, arrays):
        """Run a command: ``(result, arrays)``."""
        js_arrays = js.Object.new()
        for key, values in arrays.items():
            array = _wire.as_wire_array(values)
            # One copy: a flat numpy array becomes the typed array of its dtype.
            typed = to_js(array.reshape(-1))
            typed.shape = to_js(list(array.shape))
            setattr(js_arrays, key, typed)
        try:
            reply = js.af.call(name, to_js(args, dict_converter=js.Object.fromEntries), js_arrays)
        except JsException as error:
            raise CommandError(str(error.message)) from None
        result = reply.result.to_py() if hasattr(reply.result, "to_py") else reply.result
        reply_arrays = {}
        for key, typed in js.Object.entries(reply.arrays):
            # One copy: to_py() copies the typed array into a Python buffer,
            # which numpy then uses in place.
            reply_arrays[key] = np.asarray(typed.to_py()).reshape(typed.shape.to_py())
        return result, reply_arrays

    def close(self):
        """Nothing to do: the applet lives as long as its page."""
