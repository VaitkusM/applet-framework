"""
AppletBridge — drive an applet-framework applet from Julia.

An applet is a small WebAssembly program showing geometry in a browser; every
applet understands *commands* (`mesh.set`, `style.set`, `screenshot`, ...).
This package serves an applet to a browser on this computer and sends it
commands, with Julia arrays as the bulk data:

    using AppletBridge
    app = AppletBridge.serve("https://vaitkusm.github.io/applet-simple3d/")
    set_mesh!(app, "tri", [0 0 0; 1 0 0; 0 1 0], [1 2 3])
    fit!(app)

Conventions, all converted at this package's boundary:

  * **Points** are N×3 matrices (one point per row) or vectors of points
    (tuples, `SVector`s, 3-element vectors).
  * **Triangles** are M×3 integer matrices or vectors of index triples, and
    **1-based** as everywhere in Julia.  The applet counts from 0: the
    convenience functions (`set_mesh!`, `get_mesh`) convert, the raw `call`
    does not.
  * Arrays given to `call` keep their shape; see `src/wire.jl` for the layout.

See docs/scripting.md of applet-framework for the commands.
"""
module AppletBridge

import Downloads
import HTTP
import JSON
using HTTP: WebSockets
using Random: RandomDevice, randstring
using SHA: sha256

export CommandError, call, fit!, get_field, get_mesh, screenshot, set_field!, set_lines!, set_mesh!,
       set_points!, style!

include("wire.jl")

"""
    CommandError(message)

The applet rejected a command (unknown name, bad arguments, ...).  The
message is the applet's own, prefixed with the command name.
"""
struct CommandError <: Exception
    message::String
end
Base.showerror(io::IO, error::CommandError) = print(io, "CommandError: ", error.message)

# One connected page: its socket and the messages received from it (closed
# when the page disconnects).
struct Link
    socket::WebSockets.WebSocket
    messages::Channel{Vector{UInt8}}
end

"""
A running applet, as returned by [`serve`](@ref).  `app.url` is the address
of its page; `close(app)` disconnects it and stops the local server.
"""
mutable struct Applet
    const url::String
    const origin::String              # of the page: the only one allowed to connect
    const token::String               # secret path of the WebSocket
    const lock::ReentrantLock         # one call at a time
    @atomic link::Union{Nothing,Link}   # set by the server's tasks
    request::Int                      # id of the last request
    server::Any                       # the HTTP server, once it runs
end

Base.show(io::IO, app::Applet) =
    print(io, "Applet(", app.url, (@atomic app.link) === nothing ? ", not connected)" : ")")

# Frames larger than HTTP.jl's default limit (16 MiB) are normal: meshes, screenshots.
const MAX_FRAME_BYTES = 2^31 - 1

"""
    AppletBridge.serve(source; open_browser=true, timeout=30, refresh=false) -> Applet
    AppletBridge.serve(f, source; ...)

Show an applet in a browser on this computer and return a handle to it.

`source` is a directory holding a built applet (`build/web/dist/<name>`) or
the URL of a published one, e.g. a GitHub Pages address.  A published applet
is downloaded once into `~/.cache/appletfw` and served from there
(`refresh=true` downloads it again), so the page and the script always talk
over plain local HTTP — which works in every browser, whereas an https page
may not connect to a local server.

`open_browser` says how the page gets opened: `true` uses the default
browser; `false` only prints the address; a function is called with the
address (the tests pass one that starts a headless browser).

Blocks until the applet has connected; throws an error after `timeout`
seconds.  The second form calls `f(app)` and closes the applet afterwards.

One server on a loopback port delivers both the applet's files and the
WebSocket.  The socket only accepts a page that this server delivered
(checked with the `Origin` header) and that knows a random token, which it
gets through its address: `http://127.0.0.1:PORT/?bridge=ws://127.0.0.1:PORT/TOKEN`.
"""
function serve(source::AbstractString; open_browser=true, timeout::Real=30, refresh::Bool=false)
    files = HTTP.streamhandler(HTTP.fileserver(bundle(source, refresh); cache_control="no-store"))
    app_ref = Ref{Applet}()
    server = HTTP.listen!("127.0.0.1", 0) do stream
        WebSockets.isupgrade(stream.message) ? accept(app_ref[], stream) : files(stream)
    end
    origin = "http://127.0.0.1:$(HTTP.port(server))"
    token = randstring(RandomDevice(), 22)
    url = "$origin/?bridge=ws://127.0.0.1:$(HTTP.port(server))/$token"
    app = app_ref[] = Applet(url, origin, token, ReentrantLock(), nothing, 0, server)
    try
        if open_browser isa Function
            open_browser(url)
        elseif open_browser
            open_in_browser(url)
        else
            println("AppletBridge: open ", url)
        end
        if timedwait(() -> (@atomic app.link) !== nothing, timeout) !== :ok
            error("no applet connected within $timeout s.  Is a browser showing $url ?  " *
                  "Its lower right corner says what the bridge is doing.")
        end
    catch
        close(app)
        rethrow()
    end
    return app
end

function serve(f::Function, source::AbstractString; options...)
    app = serve(source; options...)
    try
        return f(app)
    finally
        close(app)
    end
end

# Handle a WebSocket request: check who is asking, then pass the page's
# messages on to `call` until the connection closes.
function accept(app::Applet, stream)
    if !same_bytes(stream.message.target, "/" * app.token)
        HTTP.setstatus(stream, 403)
        HTTP.startwrite(stream)
        write(stream, "wrong token\n")
        return
    end
    WebSockets.upgrade(stream; maxframesize=MAX_FRAME_BYTES,
                       check_origin=(request, origin) -> origin == app.origin) do socket
        link = Link(socket, Channel{Vector{UInt8}}(Inf))
        if !(@atomicreplace app.link nothing => link).success
            close(socket, WebSockets.CloseFrameBody(1008, "another page is already connected"))
            return
        end
        try
            for message in socket
                message isa Vector{UInt8} && put!(link.messages, message)
            end
        finally
            @atomic app.link = nothing
            close(link.messages)
        end
    end
end

# Compare without stopping at the first difference, so that the time taken says nothing about the token.
same_bytes(a::AbstractString, b::AbstractString) =
    sizeof(a) == sizeof(b) && reduce(|, codeunits(a) .⊻ codeunits(b); init=0x00) == 0x00

function open_in_browser(url::AbstractString)
    command = Sys.isapple() ? `open $url` : Sys.iswindows() ? `cmd /c start "" $url` : `xdg-open $url`
    run(command; wait=false)
    return nothing
end

"""
    close(app::Applet)

Disconnect from the applet and stop the local server.
"""
function Base.close(app::Applet)
    link = @atomic app.link
    link === nothing || close(link.socket, WebSockets.CloseFrameBody(1000, "the script closed the connection"))
    HTTP.forceclose(app.server)
    return nothing
end

# --- the general interface ----------------------------------------------------------

"""
    call(app, name, args=(;); arrays...) -> (; result, arrays)

Run the command `name`.  `args` holds its JSON arguments (a named tuple or a
`Dict`); keyword arguments are the arrays to send:

    call(app, "mesh.set", (; name="m"); points=V, triangles=F .- 1)

Returns a named tuple: `result` is the JSON the command answers with (often
`nothing`), `arrays` a `Dict` from names to arrays:

    points = call(app, "mesh.get", (; name="m")).arrays["points"]

`call` is the raw interface: arrays are sent as they are, so indices must
already be **0-based** (the convenience functions convert for you).  Throws
[`CommandError`](@ref) if the applet reports an error.  Waits as long as the
command takes; closing the page ends the wait with an error.
"""
function call(app::Applet, name::AbstractString, args=(;); arrays...)
    header, reply_arrays = lock(app.lock) do
        link = @atomic app.link
        link === nothing && error("the applet is not connected (was its page closed or reloaded?)")
        id = (app.request += 1)
        request = Dict{String,Any}("id" => id, "cmd" => name, "args" => args)
        WebSockets.send(link.socket, encode_frame(request, arrays))
        while true
            message = try
                take!(link.messages)
            catch exception
                exception isa InvalidStateException || rethrow()
                error("the applet disconnected before answering '$name'")
            end
            header, reply_arrays = decode_frame(message)
            # Skip the answer to an earlier call that was interrupted (Ctrl-C).
            get(header, "id", nothing) == id && return header, reply_arrays
        end
    end
    header["ok"] || throw(CommandError("$name: $(header["error"])"))
    return (; result=get(header, "result", nothing), arrays=reply_arrays)
end

# --- help -----------------------------------------------------------------------------
#
# A description (what the applet's `help` command returns for a command) is
# text in a fixed layout, see app/include/af/commands.hh of applet-framework:
#
#     What the command does.
#     Arguments:
#       name: string - what to call it
#     Arrays:
#       points: N x 3 numbers - the vertices
#     Returns arrays:
#       values: N numbers - one per vertex
#     Example: {"name": "m"} + points

const HOW_TO_CALL = """
How to call a command

    call(app, "camera.fit")
    call(app, "style.set", (; shading="isophotes", wireframe=true))
        The name of the command, then its arguments as a named tuple (or a
        Dict with string keys).  Leave out the optional ones you do not want
        to set.  In the descriptions, [x, y, z] is a vector of three numbers.

    camera = call(app, "camera.get").result
        What a command "Returns" is the `result` of the reply: a Dict (here
        camera["distance"], camera["target"], ...), a vector, or nothing.

    call(app, "mesh.set", (; name="m"); points=P, triangles=T)
        "Arrays" go along as keyword arguments: numeric arrays.  A matrix has
        one row per point (N x 3); indices count from 0, as in the applet.

    arrays = call(app, "mesh.get", (; name="m")).arrays
        "Returns arrays": the `arrays` of the reply, a Dict of arrays
        (arrays["points"], arrays["triangles"]).

    A command that cannot do what it is asked throws a CommandError with the
    applet's message, and has changed nothing.
"""

struct HelpSection
    kind::String                                  # Arguments | Arrays | Returns | Returns arrays
    heading::String                               # as written, without the colon
    text::String                                  # what follows the colon on the heading's line
    items::Vector{Tuple{Vector{String},String}}   # (names, meaning)
end

struct HelpExample
    args::Any                 # the arguments (a Dict), or nothing if they are not a JSON object
    arrays::Vector{String}
    source::String
end

"What the command does (lines), its sections and its examples."
function parse_help(description::AbstractString)
    text = String[]
    sections = HelpSection[]
    examples = HelpExample[]
    current = nothing
    for line in split(description, '\n')
        if isempty(strip(line))
            current = nothing
            continue
        end
        example = match(r"^Example:\s*(.*)$", line)
        heading = match(r"^(Arguments|Arrays|Returns arrays|Returns)(\s*\([^)]*\))?:\s*(.*)$", line)
        if example !== nothing
            current = nothing
            source = String(strip(example.captures[1]))
            parts = split(source, " + "; limit=2)
            args = try
                isempty(strip(parts[1])) ? Dict{String,Any}() : JSON.parse(String(parts[1]))
            catch
                nothing
            end
            arrays = length(parts) == 2 ? [String(strip(a)) for a in split(parts[2], ',') if !isempty(strip(a))] : String[]
            push!(examples, HelpExample(args isa AbstractDict ? args : nothing, arrays, source))
        elseif heading !== nothing
            current = HelpSection(heading.captures[1], heading.captures[1] * something(heading.captures[2], ""),
                                  String(strip(heading.captures[3])), Tuple{Vector{String},String}[])
            push!(sections, current)
        elseif current !== nothing && startswith(line, "  ")
            item = match(r"^([\w.]+(?:, [\w.]+)*):(?: (.*))?$", strip(line))
            if item !== nothing
                push!(current.items, ([String(n) for n in split(item.captures[1], ", ")], String(something(item.captures[2], ""))))
            elseif !isempty(current.items)      # the meaning goes on
                names, meaning = current.items[end]
                current.items[end] = (names, strip(meaning * " " * strip(line)))
            else
                current = HelpSection(current.kind, current.heading, strip(current.text * " " * strip(line)), current.items)
                sections[end] = current
            end
        else
            current = nothing
            push!(text, String(strip(line)))
        end
    end
    return (; text, sections, examples)
end

"The first sentence of a description."
function help_summary(description::AbstractString)
    text = get(parse_help(description).text, 1, "")
    sentence = match(r"^(.+?[.!?])(\s|$)", text)
    return sentence === nothing ? text : String(sentence.captures[1])
end

# A JSON value as Julia source; an object as a named tuple, its keys in the
# order in which `source`, the JSON text, has them (the parser does not keep it).
function julia_literal(value::AbstractDict, source::AbstractString)
    isempty(value) && return "(;)"
    place(key) = something(findfirst("\"$key\"", source), 0:0).start
    keys_in_order = sort!(collect(keys(value)); by=place)
    return "(; " * join(("$key=$(julia_literal(value[key], source))" for key in keys_in_order), ", ") * ")"
end
julia_literal(value::AbstractVector, source::AbstractString) =
    "[" * join((julia_literal(item, source) for item in value), ", ") * "]"
julia_literal(value::AbstractString, ::AbstractString) = repr(String(value))
julia_literal(::Nothing, ::AbstractString) = "nothing"
julia_literal(value, ::AbstractString) = string(value)

# An example (or a call without arguments) as lines of Julia.
function julia_call(name, parsed, example)
    args = example === nothing ? Dict{String,Any}() : example.args
    arrays = example === nothing ? String[] : example.arrays
    returned = [n for s in parsed.sections if s.kind == "Returns arrays" for (names, _) in s.items for n in names]
    returns = any(s -> s.kind == "Returns", parsed.sections)
    inside = "app, " * repr(String(name))
    (!isempty(args) || !isempty(arrays)) && (inside *= ", " * julia_literal(args, example.source))
    isempty(arrays) || (inside *= "; " * join(("$a=$a" for a in arrays), ", "))
    if !isempty(returned)
        return ["reply = call($inside)"; ["$a = reply.arrays[$(repr(a))]" for a in returned]]
    end
    return [returns ? "result = call($inside).result" : "call($inside)"]
end

# `text` in lines of at most `width` columns, words kept whole.
function wrap_help(text::AbstractString, width::Integer, first::AbstractString, rest::AbstractString)
    lines = String[]
    line = String(first)
    empty = true
    for word in split(text)
        if !empty && length(line) + 1 + length(word) > max(width, 30)
            push!(lines, line)
            line = String(rest)
            empty = true
        end
        line = empty ? line * word : line * " " * word
        empty = false
    end
    push!(lines, empty ? String(rstrip(line)) : line)
    return lines
end

"One command for a reader: its name, then what it does, its sections and an example call."
function format_command(name::AbstractString, description::AbstractString; width::Integer=78)
    parsed = parse_help(description)
    indent = "    "
    lines = [String(name)]
    for text in parsed.text
        append!(lines, wrap_help(text, width, indent, indent))
    end
    for section in parsed.sections
        append!(lines, wrap_help(rstrip(section.heading * ": " * section.text), width, indent, indent * "  "))
        column = min(maximum((length(join(names, ", ")) for (names, _) in section.items); init=0), 18)
        for (names, meaning) in section.items
            label = join(names, ", ")
            first = indent * "  " * rpad(label, column) * "  "
            if length(label) > column       # a long label gets a line of its own
                push!(lines, indent * "  " * label)
                first = indent * "  " * " "^column * "  "
            end
            append!(lines, wrap_help(meaning, width, first, indent * "  " * " "^column * "  "))
        end
    end
    takes = any(s -> s.kind in ("Arguments", "Arrays"), parsed.sections)
    examples = isempty(parsed.examples) ? (takes ? [] : [nothing]) : parsed.examples
    if !isempty(examples)
        push!(lines, indent * "Example:")
        for example in examples
            if example !== nothing && example.args === nothing
                push!(lines, indent * "  " * example.source)
            else
                append!(lines, [indent * "  " * line for line in julia_call(name, parsed, example)])
            end
        end
    end
    return join(lines, "\n")
end

"""
    AppletBridge.help([io], app, [pattern]; width=78)

Print how to use the applet's commands.

`help(app)` says how a command is called — how arguments and arrays are
passed, what comes back — and lists the commands, each with a line on what
it does. `help(app, "mesh.set")` describes that command in full: its
arguments, the arrays it takes, what it returns, and an example call;
`help(app, "mesh")` does so for every command with "mesh" in its name.
Lines are wrapped to `width` columns.
"""
function help(io::IO, app::Applet, pattern::Union{Nothing,AbstractString}=nothing; width::Integer=78)
    commands = Dict(String(name) => String(text) for (name, text) in call(app, "help").result)
    names = pattern === nothing ? sort!(collect(keys(commands))) :
            haskey(commands, pattern) ? [String(pattern)] :
            sort!([name for name in keys(commands) if occursin(lowercase(pattern), lowercase(name))])
    if isempty(names)
        println(io, "No command has '", pattern, "' in its name (", length(commands),
                " commands; help(app) lists all).")
        return
    end
    if pattern !== nothing
        println(io, join((format_command(name, commands[name]; width) for name in names), "\n\n"))
        println(io)
        println(io, "help(app) says how to call a command, and lists all of them.")
        return
    end
    println(io, HOW_TO_CALL)
    println(io, "Commands")
    println(io)
    column = maximum(length, names)
    group = nothing
    for name in names
        prefix = first(split(name, '.'))
        group !== nothing && prefix != group && println(io)
        group = prefix
        foreach(line -> println(io, line),
                wrap_help(help_summary(commands[name]), width, "    " * rpad(name, column) * "  ", " "^(column + 6)))
    end
    println(io)
    println(io, length(names), " commands.  help(app, \"mesh.set\") describes one in full, with its")
    println(io, "arguments and an example; help(app, \"mesh\") all with \"mesh\" in their name.")
end
help(app::Applet, pattern::Union{Nothing,AbstractString}=nothing; width::Integer=78) =
    help(stdout, app, pattern; width=width)

# --- content --------------------------------------------------------------------------

# Points in any accepted form as an N×3 Float64 matrix.
function point_matrix(points::AbstractMatrix{<:Real})
    size(points, 2) == 3 || throw(ArgumentError(
        "points must be an N×3 matrix (one point per row), not $(join(size(points), '×'))"))
    return convert(Matrix{Float64}, points)
end
point_matrix(points::AbstractVector) = row_matrix(Float64, points)

# A vector of 3-element things (tuples, SVectors, vectors) as an N×3 matrix.
function row_matrix(T::Type, rows::AbstractVector)
    all(row -> length(row) == 3, rows) || throw(ArgumentError("every element must have 3 components"))
    return T[row[j] for row in rows, j in 1:3]
end

# Triangles (1-based) in any accepted form as an M×3 matrix of 0-based indices.
function wire_triangles(triangles)
    matrix = triangles isa AbstractMatrix ? triangles : row_matrix(Int, triangles)
    size(matrix, 2) == 3 || throw(ArgumentError(
        "triangles must be an M×3 matrix (one triangle per row), not $(join(size(matrix), '×'))"))
    all(>=(1), matrix) || throw(ArgumentError("triangle indices are 1-based: the smallest allowed is 1"))
    return UInt32.(matrix .- 1)
end

# Colours and the like as JSON arrays; options that were not given are left out.
json_value(x::Union{Tuple,AbstractVector}) = collect(x)
json_value(x) = x
given(; options...) = Dict{String,Any}(String(k) => json_value(v) for (k, v) in options if v !== nothing)

"""
    set_mesh!(app, name, points, triangles)

Add or replace the triangle mesh `name`.  `points` is an N×3 matrix or a
vector of N points; `triangles` an M×3 matrix or a vector of M index triples,
**1-based** and counter-clockwise seen from outside.
"""
function set_mesh!(app::Applet, name::AbstractString, points, triangles)
    call(app, "mesh.set", (; name); points=point_matrix(points), triangles=wire_triangles(triangles))
    return nothing
end

"""
    get_mesh(app, name) -> (points, triangles)

The mesh `name`: an N×3 `Matrix{Float64}` and an M×3 `Matrix{Int}` of
**1-based** vertex indices.
"""
function get_mesh(app::Applet, name::AbstractString)
    arrays = call(app, "mesh.get", (; name)).arrays
    return arrays["points"], Int.(arrays["triangles"]) .+ 1
end

"""
    set_field!(app, name, field, values)

Attach the scalar field `field` (one value per vertex) to mesh `name`.  Show
it with `style!(app; shading="field", field)`.
"""
function set_field!(app::Applet, name::AbstractString, field::AbstractString, values::AbstractVector{<:Real})
    call(app, "mesh.setField", (; name, field); values=convert(Vector{Float64}, values))
    return nothing
end

"""
    get_field(app, name, field) -> Vector{Float64}

A scalar field of mesh `name`: one set with [`set_field!`](@ref), or the
built-in `"mean"` / `"gauss"` curvature.
"""
get_field(app::Applet, name::AbstractString, field::AbstractString) =
    call(app, "mesh.getField", (; name, field)).arrays["values"]

"""
    set_lines!(app, name, points; closed=false, color=nothing, width=nothing)
    set_lines!(app, name; segments, color=nothing, width=nothing)

Add or replace the line object `name`: a polyline through `points` (`closed`
joins its ends), or separate `segments` (2N points, two per segment).
`color` is `(r, g, b)` in [0, 1], `width` in pixels.
"""
function set_lines!(app::Applet, name::AbstractString, points=nothing;
                    segments=nothing, closed::Bool=false, color=nothing, width=nothing)
    (points === nothing) != (segments === nothing) || throw(ArgumentError("give either points or segments"))
    args = given(; name, closed, color, width)
    if segments === nothing
        call(app, "lines.set", args; points=point_matrix(points))
    else
        call(app, "lines.set", args; segments=point_matrix(segments))
    end
    return nothing
end

"""
    set_points!(app, name, points; color=nothing, size=nothing)

Add or replace the point set `name`; `size` is in pixels.
"""
function set_points!(app::Applet, name::AbstractString, points; color=nothing, size=nothing)
    call(app, "points.set", given(; name, color, size); points=point_matrix(points))
    return nothing
end

# --- appearance -------------------------------------------------------------------------

"""
    style!(app; options...) -> all display options

Set display options, e.g. `style!(app; shading="isophotes", wireframe=true)`,
and return all of them; without options it only reads them.
"""
function style!(app::Applet; options...)
    isempty(options) || call(app, "style.set", given(; options...))
    return call(app, "style.get").result
end

"""
    fit!(app)

Move the camera so that the whole scene is in view.
"""
fit!(app::Applet) = (call(app, "camera.fit"); nothing)

"""
    screenshot(app) -> Vector{UInt8}

Render a frame and return it as the bytes of a PNG file
(`write("shot.png", screenshot(app))`).
"""
screenshot(app::Applet) = call(app, "screenshot").arrays["png"]

# --- finding the applet's files -----------------------------------------------------------

# The directory to serve for `source`: a local directory itself, a URL's downloaded copy.
function bundle(source::AbstractString, refresh::Bool)
    if !startswith(source, r"https?://")
        root = abspath(expanduser(source))
        isfile(joinpath(root, "index.html")) || error("$root is not a built applet (no index.html in it)")
        return root
    end
    base = first(split(source, r"[?#]"))
    base = endswith(base, "index.html") ? chopsuffix(base, "index.html") : rstrip(base, '/') * "/"
    cache_home = get(ENV, "XDG_CACHE_HOME", "")
    isempty(cache_home) && (cache_home = joinpath(homedir(), ".cache"))
    # The same place and name as the Python package uses: one copy serves both.
    root = joinpath(cache_home, "appletfw", bytes2hex(sha256(base))[1:16])
    if refresh || !isdir(root)
        # Download next to the final place and rename: an interrupted download
        # must not be mistaken for a complete copy.
        mkpath(dirname(root))
        scratch = mktempdir(dirname(root); cleanup=false)
        try
            download_applet(base, scratch)
            rm(root; force=true, recursive=true)
            mv(scratch, root)
        catch
            rm(scratch; force=true, recursive=true)
            rethrow()
        end
    end
    return root
end

# Download the applet at the URL `base` (ending in "/") into `directory`:
# its page, the files that page refers to, and the compiled module.
function download_applet(base::AbstractString, directory::AbstractString)
    index = String(fetch_file(base, "index.html", directory))
    started = match(r"startApplet\(\s*['\"]([^'\"]+)['\"]", index)
    started === nothing && error("$base does not look like an applet-framework applet")
    name = started[1]
    # What the page itself refers to (scripts, style sheets, module imports) ...
    for reference in eachmatch(r"(?:(?:src|href)=|from\s+)[\"']([^\"']+)", index)
        fetch_file(base, reference[1], directory; required=false)
    end
    # ... and what af.js loads once it runs.
    for file in ("af.js", "bridge.js", "$name.js", "$name.wasm")
        fetch_file(base, file, directory)
    end
    fetch_file(base, "$name.data", directory; required=false)  # only applets with a data directory
    return nothing
end

# Download `reference`, relative to `base`, to the same place under
# `directory` and return its content.  References that are not plain relative
# paths inside the applet's directory are skipped, as are missing files
# unless `required`.
function fetch_file(base::AbstractString, reference::AbstractString, directory::AbstractString; required::Bool=true)
    path = replace(first(split(reference, r"[?#]")), r"^(\./)+" => "")
    # The reference comes from a web page: never let it lead outside `directory`.
    (isempty(path) || occursin(r"^[a-zA-Z][a-zA-Z0-9+.-]*:|^/|\\|(^|/)\.\.(/|$)", path)) && return UInt8[]
    target = joinpath(directory, split(path, '/')...)
    mkpath(dirname(target))
    try
        Downloads.download(base * path, target)
    catch exception
        rm(target; force=true)
        !required && exception isa Downloads.RequestError && exception.response.status == 404 && return UInt8[]
        error("cannot download $base$path: $(sprint(showerror, exception))")
    end
    return read(target)
end

end # module
