"""The wire format shared by every transport (see docs/scripting.md).

A *frame* carries one request or one reply::

    [u32 header size][u32 payload size][header: JSON][padding to 8][payload]

with little-endian sizes.  The header describes the arrays that travel with
it as ``[{"name", "dtype", "shape"}, ...]``; the payload is their bytes
(little-endian, C order) one after the other, each padded to a multiple of 8.
"""

from __future__ import annotations

import json
import struct

import numpy as np

# Element types of the wire format: kind (float, signed, unsigned) + size in bytes.
DTYPES = frozenset({"f4", "f8", "i1", "i2", "i4", "i8", "u1", "u2", "u4", "u8"})


def _pad8(size: int) -> int:
    return (size + 7) & ~7


def as_wire_array(values) -> np.ndarray:
    """Convert anything array-like to a C-contiguous array of a wire dtype.

    Booleans become ``u1``; other types that the format lacks (complex,
    float16, objects, ...) raise TypeError rather than being converted
    silently.
    """
    array = np.asarray(values)
    if array.dtype == np.bool_:
        array = array.astype(np.uint8)
    if f"{array.dtype.kind}{array.dtype.itemsize}" not in DTYPES:
        raise TypeError(f"arrays of dtype {array.dtype} cannot be sent to an applet")
    # The wire is little-endian whatever this machine or this array is.
    return np.ascontiguousarray(array, dtype=array.dtype.newbyteorder("<"))


def dtype_code(array: np.ndarray) -> str:
    """The wire name of the dtype of an array returned by `as_wire_array`."""
    return f"{array.dtype.kind}{array.dtype.itemsize}"


def encode_frame(header: dict, arrays: dict) -> bytes:
    """Build a frame.  The descriptors of `arrays` (name -> array-like) are
    added to `header` as ``header["arrays"]``."""
    wire = {name: as_wire_array(values) for name, values in arrays.items()}
    header = dict(header, arrays=[
        {"name": name, "dtype": dtype_code(a), "shape": list(a.shape)} for name, a in wire.items()])
    text = json.dumps(header, separators=(",", ":")).encode()
    payload_size = sum(_pad8(a.nbytes) for a in wire.values())
    parts = [struct.pack("<II", len(text), payload_size), text, bytes(_pad8(len(text)) - len(text))]
    for a in wire.values():
        # A flat memoryview: join() copies the data once, straight into the frame.
        parts += [a.reshape(-1).data, bytes(_pad8(a.nbytes) - a.nbytes)]
    return b"".join(parts)


def decode_frame(frame: bytes):
    """Split a frame into ``(header, arrays)``; `arrays` maps names to numpy
    arrays that own their data."""
    header_size, payload_size = struct.unpack_from("<II", frame)
    header = json.loads(frame[8:8 + header_size])
    arrays = {}
    offset = _pad8(8 + header_size)
    if offset + payload_size > len(frame):
        raise ValueError("frame is shorter than its header says")
    for d in header.get("arrays") or []:
        if d["dtype"] not in DTYPES:
            raise ValueError(f"unknown dtype {d['dtype']!r}")
        dtype = np.dtype("<" + d["dtype"])
        count = int(np.prod(d["shape"], dtype=np.int64))
        # copy(): the result must not keep the whole frame alive, nor be read-only.
        arrays[d["name"]] = np.frombuffer(frame, dtype, count, offset).reshape(d["shape"]).copy()
        offset += _pad8(count * dtype.itemsize)
    return header, arrays
