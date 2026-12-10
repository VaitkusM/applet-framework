# The wire format shared with the applet (see docs/scripting.md).
#
# A frame carries one request or one reply:
#
#   [u32 header size][u32 payload size][header: JSON][padding to 8][payload]
#
# with little-endian sizes.  The header describes the arrays that travel with
# it as [{"name", "dtype", "shape"}, ...]; the payload is their bytes, one
# after the other, each padded to a multiple of 8.
#
# Array layout.  The wire is row-major ("C order"), Julia is column-major.  An
# array keeps its *shape* on both sides — an N×3 matrix of points here is an
# N×3 array there — so its elements are reordered on the way: `permutedims`
# before sending and after receiving.  Vectors need no reordering.

# Element types of the wire format.  (Julia runs on little-endian machines
# only, so the bytes of an array are already in wire order.)
const DTYPES = Dict(
    "f4" => Float32, "f8" => Float64,
    "i1" => Int8, "i2" => Int16, "i4" => Int32, "i8" => Int64,
    "u1" => UInt8, "u2" => UInt16, "u4" => UInt32, "u8" => UInt64)
const DTYPE_CODES = Dict(type => code for (code, type) in DTYPES)

pad8(n::Integer) = (n + 7) & ~7

# Reverse the order of the dimensions: column-major <-> row-major storage.
reversedims(a::AbstractVector) = a
reversedims(a::AbstractArray) = permutedims(a, ndims(a):-1:1)

"""
    wire_array(a) -> Array

`a` as a dense array of an element type the wire format has.  `Bool`
becomes `UInt8`; other element types (`Rational`, `Complex`, `Float16`, ...)
throw an `ArgumentError` rather than being converted silently.
"""
wire_array(a::AbstractArray{Bool}) = Array{UInt8}(a)
function wire_array(a::AbstractArray{T}) where {T}
    haskey(DTYPE_CODES, T) ||
        throw(ArgumentError("arrays with element type $T cannot be sent to an applet"))
    return convert(Array{T}, a)
end

"""
    encode_frame(header, arrays) -> Vector{UInt8}

Build a frame from `header` (a `Dict{String,Any}`) and `arrays` (pairs of
name and array).  The arrays' descriptors are added as `header["arrays"]`.
"""
function encode_frame(header::AbstractDict, arrays)
    descriptors = Dict{String,Any}[]
    payload = IOBuffer()
    for (name, values) in arrays
        array = wire_array(values)
        push!(descriptors, Dict("name" => String(name), "dtype" => DTYPE_CODES[eltype(array)],
                                "shape" => collect(size(array))))
        write(payload, reversedims(array))
        write(payload, zeros(UInt8, pad8(position(payload)) - position(payload)))
    end
    text = JSON.json(merge(header, Dict("arrays" => descriptors)))
    frame = IOBuffer()
    write(frame, htol(UInt32(sizeof(text))), htol(UInt32(position(payload))), text)
    write(frame, zeros(UInt8, pad8(position(frame)) - position(frame)))
    write(frame, take!(payload))
    return take!(frame)
end

"""
    decode_frame(frame) -> (header, arrays)

Split a frame into its header (parsed JSON) and a `Dict` from the names of
its arrays to Julia arrays of the described shape.
"""
function decode_frame(frame::AbstractVector{UInt8})
    length(frame) >= 8 || throw(ArgumentError("frame is shorter than its size fields"))
    header_size, payload_size = Int.(ltoh.(reinterpret(UInt32, frame[1:8])))
    offset = pad8(8 + header_size)  # of the next array, 0-based
    8 + header_size <= length(frame) && (payload_size == 0 || offset + payload_size <= length(frame)) ||
        throw(ArgumentError("frame is shorter than its header says"))
    header = JSON.parse(String(frame[9:8 + header_size]))
    arrays = Dict{String,Array}()
    for descriptor in something(get(header, "arrays", nothing), ())
        T = DTYPES[descriptor["dtype"]]
        shape = Int.(descriptor["shape"])
        bytes = prod(shape) * sizeof(T)
        # A copy, so that the array owns its (properly aligned) memory.
        values = collect(reinterpret(T, frame[offset + 1:offset + bytes]))
        arrays[descriptor["name"]] = reversedims(reshape(values, reverse(shape)...))
        offset += pad8(bytes)
    end
    return header, arrays
end
