# AppletBridge.jl

Drive an [applet-framework](https://github.com/VaitkusM/applet-framework)
applet — a WebAssembly geometry viewer running in your browser — from Julia.

```julia
using Pkg; Pkg.develop(path="script/julia/AppletBridge")    # from a checkout of applet-framework
```

```julia
using AppletBridge

app = AppletBridge.serve("https://vaitkusm.github.io/applet-simple3d/")   # opens your browser
V = [0.0 0 0; 1 0 0; 0 1 0; 0 0 1]            # N×3: one point per row
F = [1 3 2; 1 2 4; 1 4 3; 2 3 4]              # M×3, 1-based, counter-clockwise
set_mesh!(app, "tet", V, F)
set_field!(app, "tet", "height", V[:, 3])
style!(app; shading="field", field="height", wireframe=true)
fit!(app)
write("tet.png", screenshot(app))
close(app)
```

`serve` takes the URL of a published applet (downloaded once into
`~/.cache/appletfw`) or the directory of a built one
(`build/web/dist/<name>`). It serves the applet to a browser on this computer
and returns once the page has connected back over a local WebSocket.

## Conventions

- **Triangle indices are 1-based here and 0-based in the applet.**
  `set_mesh!` and `get_mesh` convert. The raw `call` does not: it sends and
  returns arrays exactly as they are.
- **Points** are N×3 matrices (one point per row) or vectors of points:
  tuples, `SVector`s or 3-element vectors. Triangles likewise: M×3 matrices or
  vectors of triples. Results are matrices.
- **Arrays keep their shape** across the bridge: an N×3 matrix is an `N x 3`
  array in the applet. (The wire is row-major, Julia column-major; the
  package reorders the elements, see `src/wire.jl`.)
- Colours are `(r, g, b)` in [0, 1].

## Interface

```julia
app = AppletBridge.serve(source; open_browser=true, timeout=30, refresh=false)
AppletBridge.serve(source) do app ... end      # closes at the end

call(app, name, args=(;); arrays...)           # -> (; result, arrays)
    # call(app, "style.set", (; shading="isophotes"))
    # call(app, "mesh.set", (; name="m"); points=V, triangles=F .- 1)      # raw: 0-based
    # call(app, "mesh.get", (; name="m")).arrays["points"]

set_mesh!(app, name, points, triangles)
points, triangles = get_mesh(app, name)        # Matrix{Float64}, Matrix{Int} (1-based)
set_field!(app, name, field, values)           # one scalar per vertex
values = get_field(app, name, field)           # also the built-in "mean" / "gauss" curvature
set_lines!(app, name, points; closed=false, color=nothing, width=nothing)   # a polyline
set_lines!(app, name; segments=pairs)          # 2N points: N separate segments
set_points!(app, name, points; color=nothing, size=nothing)
style!(app; options...)                        # set display options; returns all of them
fit!(app)                                      # frame the scene
png = screenshot(app)                          # Vector{UInt8}: a PNG file
AppletBridge.help(app)                         # how commands are called, and the list of them
AppletBridge.help(app, "mesh.set")             # one command: arguments, arrays, result, an example
close(app)
```

`serve` and `help` are not exported (they would clash with other packages);
everything else is. A command that the applet rejects throws `CommandError`.
All commands, the wire format and the security model are described in
[docs/scripting.md](../../../docs/scripting.md).

Dependencies: [HTTP.jl](https://github.com/JuliaWeb/HTTP.jl) 2 (the local
HTTP + WebSocket server) and [JSON.jl](https://github.com/JuliaIO/JSON.jl) 1;
Julia 1.10 or later.

## Tests

```sh
AF_DIST=$PWD/build/web/dist/hello julia --project=script/julia/AppletBridge -e 'using Pkg; Pkg.test()'
```

The wire format is tested on its own; the end-to-end part drives the built
applet in `AF_DIST` in headless Chrome (`CHROME` overrides its location) and
is skipped, with a warning, without one.
