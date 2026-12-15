# Tests of AppletBridge.
#
#   AF_DIST=build/web/dist/hello julia --project=script/julia/AppletBridge -e 'using Pkg; Pkg.test()'
#
# The wire format is tested on its own.  The end-to-end part drives a built
# applet (`AF_DIST`, default: the framework's build/web/dist/hello) in
# headless Chrome (`CHROME` overrides where it is looked for) and is skipped,
# with a warning, if either is missing.

using AppletBridge
using Test

const REPOSITORY = normpath(joinpath(@__DIR__, "..", "..", "..", ".."))
const DIST = get(ENV, "AF_DIST", joinpath(REPOSITORY, "build", "web", "dist", "hello"))
const CHROME = findfirst(isfile, Dict(path => path for path in [
    get(ENV, "CHROME", ""),
    "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome",
    "/usr/bin/google-chrome", "/usr/bin/chromium", "/usr/bin/chromium-browser",
    "C:/Program Files/Google/Chrome/Application/chrome.exe"]))

# For serve(open_browser=...): show the page in a headless Chrome of its own.
const browsers = Base.Process[]
# They are closed at the end of the tests; this is for a run that does not
# get there (an error outside a test set).
atexit(() -> foreach(kill, browsers))
function open_headless(url)
    profile = mktempdir()
    options = `--headless=new --window-size=1024,768 --user-data-dir=$profile --no-first-run --no-sandbox
               --enable-unsafe-swiftshader --ignore-gpu-blocklist $url`
    if isfile("/bin/sh")
        # Chrome leaves when its debugging pipe (descriptor 3) is closed.
        # That pipe is made the one from this process, so that Chrome goes
        # when the tests do, however they end — a kill included (which is
        # what an interrupted Pkg.test() does to them).
        command = `/bin/sh -c 'exec "$0" "$@" 3<&0 4>/dev/null' $CHROME --remote-debugging-pipe $options`
        push!(browsers, open(pipeline(command; stdout=devnull, stderr=devnull), "w"))
    else
        push!(browsers, run(pipeline(`$CHROME $options`; stdout=devnull, stderr=devnull); wait=false))
    end
end

# A bumpy n×n grid: points (N×3), triangles (M×3, 1-based) and the height of each point.
function height_field(n=40)
    xs = range(-1, 1; length=n)
    points = [(x, y, 0.3 * sin(3x) * cos(3y)) for x in xs for y in xs]
    index(i, j) = (i - 1) * n + j
    triangles = NTuple{3,Int}[]
    for i in 1:n-1, j in 1:n-1
        push!(triangles, (index(i, j), index(i + 1, j), index(i, j + 1)))
        push!(triangles, (index(i, j + 1), index(i + 1, j), index(i + 1, j + 1)))
    end
    return points, triangles, last.(points)
end

@testset "AppletBridge" begin

@testset "wire format" begin
    arrays = (; matrix=[1.0 2.0 3.0; 4.0 5.0 6.0], odd=UInt8[1, 2, 3], flags=[true, false],
              cube=reshape(Int32.(1:24), 2, 3, 4), empty=zeros(Float32, 0, 3))
    frame = AppletBridge.encode_frame(Dict{String,Any}("id" => 7, "cmd" => "x"), pairs(arrays))
    @test length(frame) % 8 == 0
    header, decoded = AppletBridge.decode_frame(frame)
    @test header["id"] == 7 && header["cmd"] == "x"
    for (name, array) in pairs(arrays)
        @test size(decoded[String(name)]) == size(array)
        @test decoded[String(name)] == array
    end
    @test eltype(decoded["flags"]) == UInt8 && eltype(decoded["cube"]) == Int32

    # Row-major on the wire: the first row of the matrix comes first.
    descriptor = only(d for d in header["arrays"] if d["name"] == "matrix")
    @test descriptor["dtype"] == "f8" && descriptor["shape"] == [2, 3]
    plain = AppletBridge.encode_frame(Dict{String,Any}(), [:m => [1.0 2.0 3.0; 4.0 5.0 6.0]])
    @test reinterpret(Float64, plain[end-47:end]) == 1:6

    @test_throws ArgumentError AppletBridge.encode_frame(Dict{String,Any}(), [:x => [1 // 2]])
    @test_throws ArgumentError AppletBridge.decode_frame(frame[1:20])
end

@testset "conventions" begin
    @test AppletBridge.point_matrix([(0, 0, 0), (1, 2, 3)]) == [0.0 0 0; 1 2 3]
    @test AppletBridge.point_matrix([[1, 2, 3]]) == [1.0 2 3]
    @test_throws ArgumentError AppletBridge.point_matrix(zeros(3, 4))
    @test AppletBridge.wire_triangles([1 2 3; 3 2 4]) == UInt32[0 1 2; 2 1 3]
    @test AppletBridge.wire_triangles([(1, 2, 3)]) == UInt32[0 1 2]
    @test_throws ArgumentError AppletBridge.wire_triangles([0 1 2])  # 0-based by mistake
end

if !isfile(joinpath(DIST, "bridge.js")) || CHROME === nothing
    @warn "Skipping the browser tests: need a built applet (AF_DIST) and Chrome (CHROME)" DIST CHROME
else
    @testset "applet in headless Chrome" begin
        @test_throws ErrorException AppletBridge.serve(DIST; open_browser=url -> nothing, timeout=0.5)

        app = AppletBridge.serve(DIST; open_browser=open_headless, timeout=60)
        try
            points, triangles, height = height_field()

            @test haskey(call(app, "help").result, "mesh.set")

            # A mesh goes there and comes back unchanged, indices 1-based on this side.
            set_mesh!(app, "m", points, triangles)
            points_back, triangles_back = get_mesh(app, "m")
            @test points_back isa Matrix{Float64} && triangles_back isa Matrix{Int}
            @test points_back == AppletBridge.point_matrix(points)
            @test triangles_back == [t[j] for t in triangles, j in 1:3]
            @test minimum(triangles_back) == 1 && maximum(triangles_back) == length(points)
            @test any(entry -> entry["name"] == "m", call(app, "scene.list").result)
            # ... and the raw interface shows the 0-based indices of the wire.
            @test minimum(call(app, "mesh.get", (; name="m")).arrays["triangles"]) == 0

            # A scalar field, styled, in a screenshot.
            call(app, "scene.clear")
            empty = screenshot(app)
            set_mesh!(app, "m", AppletBridge.point_matrix(points), [t[j] for t in triangles, j in 1:3])
            set_field!(app, "m", "height", height)
            @test get_field(app, "m", "height") == height
            style = style!(app; shading="field", field="height", wireframe=true)
            @test style["shading"] == "field" && style["field"] == "height" && style["wireframe"] == true
            set_lines!(app, "edge", points[1:40]; color=(1, 0, 0), width=3)
            set_lines!(app, "pair"; segments=[0 0 0; 0 0 1])
            set_points!(app, "corners", points[[1, 40, end - 39, end]]; size=10)
            fit!(app)
            shot = screenshot(app)
            @test shot[1:8] == b"\x89PNG\r\n\x1a\n"
            width, height_px = ntoh.(reinterpret(UInt32, shot[17:24]))
            @test width >= 800 && height_px >= 600
            # Not a blank frame: the coloured mesh makes the image differ from
            # the empty scene and compress far worse.
            @test shot != empty && length(shot) > 2 * length(empty) && length(shot) > 20_000

            # Errors of the applet arrive as CommandError; it keeps answering.
            @test_throws CommandError call(app, "no.such.command")
            @test_throws CommandError get_mesh(app, "missing")
            @test_throws CommandError style!(app; shadng="field")
            @test call(app, "stats").result["objects"] >= 1
            # help(app): how to call, then a line per command; help(app, name): one in full.
            listing = sprint(AppletBridge.help, app)
            @test startswith(listing, "How to call a command")
            @test occursin(r"^    mesh\.set +Add a triangle mesh to the scene"m, listing)
            @test all(length(line) <= 78 for line in split(listing, '\n'))
            one = sprint(io -> AppletBridge.help(io, app, "mesh.set"))
            @test startswith(one, "mesh.set\n    Add a triangle mesh")
            @test occursin("      points     N x 3 numbers - the vertices", one)
            @test occursin("      call(app, \"mesh.set\", (; name=\"m\"); points=points, triangles=triangles)", one)
            @test !occursin("mesh.setField", one)
            got = sprint(io -> AppletBridge.help(io, app, "mesh.get"))
            @test occursin("      reply = call(app, \"mesh.get\", (; name=\"m\"))\n      points = reply.arrays[\"points\"]", got)
            camera = sprint(io -> AppletBridge.help(io, app, "camera"))
            @test occursin("camera.fit\n", camera) && !occursin("mesh.set", camera)
            @test occursin("      result = call(app, \"camera.get\").result", camera)
            # The arguments of an example keep the order in which they are written.
            @test occursin("call(app, \"camera.set\", (; direction=[0, 0, -1], up=[0, 1, 0], distance=5))", camera)
            @test occursin("call(app, \"object.show\", (; name=\"m\", visible=false))",
                           sprint(io -> AppletBridge.help(io, app, "object.show")))
            @test occursin("No command", sprint(io -> AppletBridge.help(io, app, "nothing-like-this")))
        finally
            close(app)
        end
        @test_throws ErrorException call(app, "stats")  # closed

        # An applet published on a web server is downloaded once and served locally.
        HTTP = AppletBridge.HTTP
        site = HTTP.serve!(HTTP.fileserver(DIST), "127.0.0.1", 0)
        cache = mktempdir()
        try
            withenv("XDG_CACHE_HOME" => cache) do
                AppletBridge.serve("http://127.0.0.1:$(HTTP.port(site))/"; open_browser=open_headless, timeout=60) do app
                    @test haskey(call(app, "help").result, "mesh.set")
                end
            end
        finally
            HTTP.forceclose(site)
        end
        copy = only(readdir(joinpath(cache, "appletfw"); join=true))
        @test issubset(["index.html", "af.js", "bridge.js"], readdir(copy))
    end
    foreach(kill, browsers)
end

end
