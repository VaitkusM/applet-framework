"""Reading the descriptions of an applet's commands, and laying them out.

A description (the text the applet's `help` command returns for a command) is
written in a fixed layout, see app/include/af/commands.hh::

    What the command does.
    Arguments:
      name: string - what to call it
    Arrays:
      points: N x 3 numbers - the vertices
    Returns arrays:
      values: N numbers - one per vertex
    Example: {"name": "m"} + points

`parse` takes such a text apart, `format_help` prints commands for a reader
with the example written as a Python call, and `check_help` says where a
description leaves the layout.
"""

from __future__ import annotations

import json
import re
import textwrap

_SECTION = re.compile(r"^(Arguments|Arrays|Returns arrays|Returns)(\s*\([^)]*\))?:\s*(.*)$")
_EXAMPLE = re.compile(r"^Example:\s*(.*)$")

HOW_TO_CALL = """\
How to call a command

    app.call("camera.fit")
    app.call("style.set", {"shading": "isophotes", "wireframe": True})
        The name of the command, then its arguments as a dict.  Leave out
        the optional ones you do not want to set.  In the descriptions,
        true / false are Python's True / False and [x, y, z] is a list of
        three numbers.

    camera = app.call("camera.get")
        What a command "Returns" is the value of the call: a dict (here
        camera["distance"], camera["target"], ...), a list, or None.

    app.call("mesh.set", {"name": "m"}, points=P, triangles=T)
        "Arrays" go along as keyword arguments: numpy arrays, or anything
        numpy.asarray takes, such as nested lists.

    result, arrays = app.call("mesh.get", {"name": "m"}, return_arrays=True)
        "Returns arrays": ask for them with return_arrays=True; arrays is a
        dict of numpy arrays (arrays["points"], arrays["triangles"]).

    A command that cannot do what it is asked raises appletfw.CommandError
    with the applet's message, and has changed nothing.
"""


def parse(description):
    """A description taken apart: ``{"text": [...], "sections": [...],
    "examples": [...]}``.

    `text` is the lines outside the sections (what the command does, and
    notes).  A section is ``{"kind", "heading", "text", "items"}``: `kind` is
    "Arguments", "Arrays", "Returns" or "Returns arrays", `heading` the line as
    written without its colon ("Arguments (all optional)"), `text` what follows
    the colon on that line, and `items` a list of ``(names, meaning)`` — the
    names as a list, since a line may describe several ("x, y: numbers").  An
    example is ``{"args": dict, "arrays": [names], "source": text}``; `args` is
    None if the text is not a JSON object.
    """
    parsed = {"text": [], "sections": [], "examples": []}
    section = None
    for line in str(description).splitlines():
        if not line.strip():
            section = None
            continue
        example = _EXAMPLE.match(line)
        heading = _SECTION.match(line)
        if example:
            section = None
            source = example.group(1).strip()
            arguments, _, arrays = source.partition(" + ")
            try:
                args = json.loads(arguments) if arguments.strip() else {}
            except ValueError:
                args = None
            parsed["examples"].append({
                "args": args if isinstance(args, dict) else None,
                "arrays": [name.strip() for name in arrays.split(",") if name.strip()],
                "source": source,
            })
        elif heading:
            section = {"kind": heading.group(1), "heading": (heading.group(1) + (heading.group(2) or "")),
                       "text": heading.group(3).strip(), "items": []}
            parsed["sections"].append(section)
        elif section is not None and line.startswith("  "):
            names, colon, meaning = line.strip().partition(": ")
            if colon and re.fullmatch(r"[\w.]+(, [\w.]+)*", names):
                section["items"].append(([name.strip() for name in names.split(",")], meaning.strip()))
            elif line.strip().endswith(":") and re.fullmatch(r"[\w.]+(, [\w.]+)*", line.strip()[:-1]):
                section["items"].append(([name.strip() for name in line.strip()[:-1].split(",")], ""))
            elif section["items"]:  # the meaning goes on
                names, meaning = section["items"][-1]
                section["items"][-1] = (names, (meaning + " " + line.strip()).strip())
            else:
                section["text"] = (section["text"] + " " + line.strip()).strip()
        else:
            section = None
            parsed["text"].append(line.strip())
    return parsed


def summary(description):
    """The first sentence of a description."""
    text = " ".join(parse(description)["text"][:1])
    match = re.match(r"(.+?[.!?])(\s|$)", text)
    return match.group(1) if match else text


def _names(parsed, kinds):
    return {name for section in parsed["sections"] if section["kind"] in kinds
            for names, _ in section["items"] for name in names}


def check_help(commands):
    """What is wrong with the descriptions in `commands` (name -> description),
    as a list of sentences; empty if they all follow the layout.

    Checked: a command says what it does, in a first sentence short enough
    for the list of commands (70 characters); one that takes arguments or
    arrays gives an example; an example is a JSON object, and it uses only
    arguments and arrays that the description names.
    """
    problems = []
    for name in sorted(commands):
        parsed = parse(commands[name])
        if not parsed["text"]:
            problems.append(f"{name}: does not say what it does")
        elif len(summary(commands[name])) > 70:
            problems.append(f"{name}: the first sentence is longer than 70 characters")
        takes = [s for s in parsed["sections"] if s["kind"] in ("Arguments", "Arrays")]
        if takes and not parsed["examples"]:
            problems.append(f"{name}: takes arguments or arrays but gives no example")
        for section in parsed["sections"]:
            if not section["items"] and not section["text"]:
                problems.append(f"{name}: the section '{section['heading']}' is empty")
        arguments, arrays = _names(parsed, ("Arguments",)), _names(parsed, ("Arrays",))
        for example in parsed["examples"]:
            if example["args"] is None:
                problems.append(f"{name}: the example is not a JSON object: {example['source']}")
                continue
            for key in example["args"]:
                if key not in arguments:
                    problems.append(f"{name}: the example uses the argument '{key}', which is not described")
            for array in example["arrays"]:
                if array not in arrays:
                    problems.append(f"{name}: the example sends the array '{array}', which is not described")
    return problems


def _literal(value):
    """A JSON value as Python source."""
    if isinstance(value, dict):
        return "{" + ", ".join(f"{json.dumps(key)}: {_literal(item)}" for key, item in value.items()) + "}"
    if isinstance(value, list):
        return "[" + ", ".join(_literal(item) for item in value) + "]"
    if value is True:
        return "True"
    if value is False:
        return "False"
    if value is None:
        return "None"
    return json.dumps(value)


def python_call(name, parsed, example=None):
    """An example of `parsed` (or a call without arguments) as lines of Python."""
    args = example["args"] if example else {}
    arrays = example["arrays"] if example else []
    returned = [n for s in parsed["sections"] if s["kind"] == "Returns arrays" for names, _ in s["items"] for n in names]
    returns = any(s["kind"] == "Returns" for s in parsed["sections"])
    inside = [json.dumps(name)]
    if args:
        inside.append(_literal(args))
    inside += [f"{array}={array}" for array in arrays]
    if returned:
        inside.append("return_arrays=True")
    call = f"app.call({', '.join(inside)})"
    if returned:
        return [f"result, arrays = {call}"] + [f"{array} = arrays[{json.dumps(array)}]" for array in returned]
    return [f"result = {call}" if returns else call]


def _wrap(text, width, first, rest):
    # (Choices such as none|mat|base and names such as h-width stay whole.)
    return textwrap.wrap(text, max(width, 30), initial_indent=first, subsequent_indent=rest,
                         break_long_words=False, break_on_hyphens=False) or [first.rstrip()]


def format_command(name, description, width=78, call=python_call):
    """One command for a reader: its name, then, indented, what it does, its
    sections with the names of the items in a column, and its examples as
    calls (`call` turns one into lines of code)."""
    parsed = parse(description)
    indent = "    "
    lines = [name]
    for text in parsed["text"]:
        lines += _wrap(text, width, indent, indent)
    for section in parsed["sections"]:
        lines += _wrap(f"{section['heading']}: {section['text']}".rstrip(), width, indent, indent + "  ")
        column = max((len(", ".join(names)) for names, _ in section["items"]), default=0)
        column = min(column, 18)
        for names, meaning in section["items"]:
            label = ", ".join(names)
            first = f"{indent}  {label:<{column}}  "
            if len(label) > column:  # a long label gets a line of its own
                lines.append(f"{indent}  {label}")
                first = f"{indent}  {'':<{column}}  "
            lines += _wrap(meaning, width, first, f"{indent}  {'':<{column}}  ")
    examples = parsed["examples"] or ([None] if not any(
        s["kind"] in ("Arguments", "Arrays") for s in parsed["sections"]) else [])
    if examples:
        lines.append(f"{indent}Example:")
        for example in examples:
            if example is not None and example["args"] is None:
                lines.append(f"{indent}  {example['source']}")
            else:
                lines += [f"{indent}  {line}" for line in call(name, parsed, example)]
    return "\n".join(lines)


def select(commands, pattern):
    """The names in `commands` that `pattern` asks for: the command of that
    name if there is one, else all with the text in their name (whatever the
    case); all commands for None."""
    if pattern is None:
        return sorted(commands)
    if pattern in commands:
        return [pattern]
    return sorted(name for name in commands if pattern.lower() in name.lower())


def format_help(commands, pattern=None, width=78):
    """The text `Applet.help` prints.

    Without `pattern`: how to call a command, then every command of
    `commands` (name -> description) with the first sentence of its
    description, in groups (``camera.*``, ``mesh.*``, ...).  With a pattern:
    the commands it selects (see `select`) in full.
    """
    names = select(commands, pattern)
    if not names:
        return f"No command has '{pattern}' in its name ({len(commands)} commands; help() lists all)."
    if pattern is not None:
        entries = [format_command(name, commands[name], width) for name in names]
        return "\n\n".join(entries) + "\n\nhelp() says how to call a command, and lists all of them."
    lines = [HOW_TO_CALL, "Commands", ""]
    column = max(map(len, names))
    group = None
    for name in names:
        if group is not None and name.split(".")[0] != group:
            lines.append("")
        group = name.split(".")[0]
        lines += _wrap(summary(commands[name]), width, f"    {name:<{column}}  ", f"    {'':<{column}}  ")
    lines += ["", f"{len(names)} commands.  help(\"mesh.set\") describes one in full, with its arguments",
              "and an example; help(\"mesh\") all that have \"mesh\" in their name."]
    return "\n".join(lines)
