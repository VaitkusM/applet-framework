"""The handle to a running applet: `call` plus conveniences for common commands."""

from __future__ import annotations

import textwrap

import numpy as np


class CommandError(RuntimeError):
    """The applet rejected a command (unknown name, bad arguments, ...).

    The message is the applet's own, prefixed with the command name.
    """


def format_help(commands, pattern=None, width=78):
    """The text `Applet.help` prints: every command of `commands` (name ->
    description) whose name contains `pattern`, sorted by name, each name on
    a line of its own with its description under it, indented and wrapped to
    `width` columns; a blank line between the groups of names (``camera.*``,
    ``mesh.*``, ...)."""
    names = sorted(name for name in commands if pattern is None or pattern.lower() in name.lower())
    if not names:
        return f"No command has '{pattern}' in its name ({len(commands)} commands; help() lists all)."
    indent = "    "
    lines = []
    group = None
    for name in names:
        if group is not None and name.split(".")[0] != group:
            lines.append("")
        group = name.split(".")[0]
        lines.append(name)
        # (Choices such as none|mat|base and names such as h-width stay whole.)
        lines.extend(textwrap.wrap(" ".join(str(commands[name]).split()), max(width, 20),
                                   initial_indent=indent, subsequent_indent=indent,
                                   break_long_words=False, break_on_hyphens=False))
    if pattern is None:
        lines += ["", f"{len(names)} commands. call(name, args) runs one;",
                  "help('mesh') lists those with 'mesh' in the name."]
    return "\n".join(lines)


class Applet:
    """A running applet.  Create one with `appletfw.serve` or `appletfw.connect`.

    Everything goes through `call`; the other methods are thin wrappers
    around the built-in commands (docs/scripting.md lists them all, as does
    `help`).  Conventions: points are ``N x 3`` float arrays, triangles are
    ``M x 3`` arrays of 0-based vertex indices, counter-clockwise seen from
    outside; colours are ``(r, g, b)`` in [0, 1].

    Calls are synchronous and may come from any thread (one at a time).
    Use the applet as a context manager, or call `close`, to shut the
    connection down.
    """

    def __init__(self, transport):
        # A transport has call(name, args, arrays) -> (result, arrays) and close().
        self._transport = transport

    # --- the general interface -------------------------------------------------

    def call(self, name, args=None, *, return_arrays=False, **arrays):
        """Run the command `name` and return its result.

        `args` is a dict of JSON-like arguments; keyword arguments are the
        arrays to send (anything `numpy.asarray` accepts)::

            app.call("mesh.set", {"name": "m"}, points=V, triangles=F)

        The result is whatever JSON the command returns (often None).  Many
        commands answer with arrays instead; pass ``return_arrays=True`` to
        get ``(result, arrays)``, where `arrays` maps names to numpy arrays::

            _, arrays = app.call("mesh.get", {"name": "m"}, return_arrays=True)

        Raises `CommandError` if the applet reports an error and
        `ConnectionError` if it is not connected or does not answer.
        """
        result, reply_arrays = self._transport.call(name, args or {}, arrays)
        return (result, reply_arrays) if return_arrays else result

    def close(self):
        """Disconnect from the applet and stop the local servers."""
        self._transport.close()

    def __enter__(self):
        return self

    def __exit__(self, *exc_info):
        self.close()

    def help(self, pattern=None, width=78):
        """Print the applet's commands with what they do: all of them, or
        those with `pattern` in their name (``app.help("camera")``).  The
        descriptions are wrapped to `width` columns."""
        print(format_help(self.call("help"), pattern, width))

    # --- content ------------------------------------------------------------------

    def set_mesh(self, name, points, triangles):
        """Add or replace the triangle mesh `name`: `points` (N x 3) and
        `triangles` (M x 3, 0-based indices into `points`)."""
        self.call("mesh.set", {"name": name}, points=points, triangles=triangles)

    def get_mesh(self, name):
        """The mesh `name` as ``(points, triangles)``: float64 (N x 3) and
        uint32 (M x 3)."""
        _, arrays = self.call("mesh.get", {"name": name}, return_arrays=True)
        return arrays["points"], arrays["triangles"]

    def set_field(self, name, field, values):
        """Attach the scalar field `field` (one value per vertex) to mesh
        `name`.  Show it with ``style(shading="field", field=field)``."""
        self.call("mesh.setField", {"name": name, "field": field}, values=values)

    def get_field(self, name, field):
        """A scalar field of mesh `name` as a float64 array: one set with
        `set_field`, or the built-in "mean" / "gauss" curvature."""
        _, arrays = self.call("mesh.getField", {"name": name, "field": field}, return_arrays=True)
        return arrays["values"]

    def set_lines(self, name, points=None, *, segments=None, closed=False, color=None, width=None):
        """Add or replace the line object `name`: either a polyline through
        `points` (N x 3; `closed` joins the ends) or separate `segments`
        (2N x 3, two points each).  `width` is in pixels."""
        if (points is None) == (segments is None):
            raise ValueError("give either points or segments")
        args = _without_none(name=name, closed=closed, color=color, width=width)
        if segments is None:
            self.call("lines.set", args, points=points)
        else:
            self.call("lines.set", args, segments=segments)

    def set_points(self, name, points, *, color=None, size=None):
        """Add or replace the point set `name` (N x 3); `size` is in pixels."""
        self.call("points.set", _without_none(name=name, color=color, size=size), points=points)

    # --- appearance -----------------------------------------------------------------

    def style(self, **options):
        """Set display options and return all of them, e.g.
        ``style(shading="isophotes", wireframe=True)``; without arguments it
        only reads them."""
        if options:
            self.call("style.set", options)
        return self.call("style.get")

    def fit(self):
        """Move the camera so that the whole scene is in view."""
        self.call("camera.fit")

    def screenshot(self) -> bytes:
        """Render a frame and return it as the bytes of a PNG file."""
        _, arrays = self.call("screenshot", return_arrays=True)
        return arrays["png"].tobytes()


def _without_none(**args):
    """The arguments that were given: an omitted option keeps the applet's default."""
    return {key: _plain(value) for key, value in args.items() if value is not None}


def _plain(value):
    """numpy values as JSON-compatible Python ones (a colour may be an array)."""
    return value.tolist() if isinstance(value, (np.ndarray, np.generic)) else value
