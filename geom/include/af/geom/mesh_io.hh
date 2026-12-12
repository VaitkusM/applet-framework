// Reading and writing triangle meshes.
//
// Readers work on the file *contents* rather than on a path: in the browser
// there is no file system, data arrives from a file picker, drag and drop or
// fetch(). They parse in a single pass at memory speed, so multi-megabyte
// files load without a noticeable pause.
#pragma once

#include "af/geom/mesh.hh"

#include <string>
#include <string_view>

namespace af {

/// Format name of a file: its extension in lower case without the dot, e.g.
/// "obj" for "models/Bunny.OBJ"; "" if the file name has no extension.
std::string formatOf(std::string_view filename);

/// True for the formats readMesh() understands: "obj", "ply", "stl", "off".
bool isMeshFormat(std::string_view format);

/// Parses a mesh file. `data` is the complete file contents, `format` a name
/// as returned by formatOf().
///
///  - obj: `v` and `f` records (`i`, `i/j`, `i//k`, `i/j/k`; negative indices
///         count back from the last vertex); everything else is ignored.
///  - ply: ASCII and binary (either byte order); x, y, z of the `vertex`
///         element and the `vertex_indices` / `vertex_index` list of the `face`
///         element, of any scalar type; all other data is skipped.
///  - stl: binary and ASCII; vertices at exactly equal positions are merged and
///         triangles that are degenerate after merging are dropped.
///  - off: plain `OFF` with `#` comments.
///
/// Polygons are triangulated as a fan around their first vertex; faces with
/// fewer than three vertices are ignored.
///
/// Throws af::Error with a message for the user if the format is unknown, the
/// data is malformed or truncated, an index is out of range, a vertex has a
/// coordinate that is not a finite number, or the file contains no triangle.
/// The returned mesh therefore always satisfies the TriMesh index
/// precondition and has finite bounds.
TriMesh readMesh(std::string_view data, std::string_view format);

/// Wavefront OBJ text (`v` and `f` records). Coordinates are written with the
/// shortest representation that reads back to the same double.
std::string writeOBJ(const TriMesh& mesh);

/// Binary STL (the returned string holds bytes, not text). Coordinates are
/// rounded to single precision, as the format demands; facet normals are
/// computed from the triangles.
std::string writeSTL(const TriMesh& mesh);

}  // namespace af
