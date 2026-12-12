#include "af/geom/mesh_io.hh"

#include "bytes.hh"
#include "text.hh"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace af {
namespace {

using detail::Scanner;

[[noreturn]] void fail(const std::string& message) { throw Error(message); }

/// Converts a number read from a file into an index (or a list length).
Index toIndex(double value, const char* format) {
  if (!(value >= 0 && value <= std::numeric_limits<Index>::max())) {
    fail(std::string(format) + ": invalid vertex index or count");
  }
  return static_cast<Index>(value);
}

/// Triangulates a polygon, fed one corner at a time, as a fan around its
/// first corner. Fewer than three corners produce nothing.
class Fan {
 public:
  explicit Fan(TriMesh& mesh) : triangles_(mesh.triangles) {}

  void add(Index corner) {
    if (count_ == 0) first_ = corner;
    if (count_ >= 2) triangles_.push_back({first_, previous_, corner});
    previous_ = corner;
    ++count_;
  }

 private:
  std::vector<std::array<Index, 3>>& triangles_;
  Index first_ = 0, previous_ = 0;
  int count_ = 0;
};

/// How many records to reserve room for when a file announces `count` of
/// them and `bytesLeft` of data follow.  A corrupt count must not cause a
/// huge allocation: a record takes at least a few bytes, and beyond a modest
/// number the vector may as well grow as the records arrive.
std::size_t reservable(std::size_t count, std::size_t bytesLeft) {
  constexpr std::size_t kMinRecordBytes = 3, kAtMost = std::size_t{1} << 20;
  return std::min({count, bytesLeft / kMinRecordBytes, kAtMost});
}

// --- OBJ ---------------------------------------------------------------------

TriMesh readOBJ(std::string_view data) {
  TriMesh mesh;
  // A guess that avoids most reallocations: `v` and `f` lines are rarely
  // shorter than 24 bytes, and normals / texture coordinates share the file.
  mesh.points.reserve(data.size() / 64);
  mesh.triangles.reserve(data.size() / 64);

  Scanner file(data);
  for (std::size_t lineNumber = 1; !file.rest().empty(); ++lineNumber) {
    const auto failHere = [&](const char* message) {
      fail("OBJ line " + std::to_string(lineNumber) + ": " + message);
    };
    Scanner line(file.line());
    const std::string_view tag = line.word();
    if (tag == "v") {
      Vec3 p;  // a fourth coordinate (w) or a colour may follow; ignored
      if (!(line.parse(p.x()) && line.parse(p.y()) && line.parse(p.z()))) {
        failHere("expected three vertex coordinates");
      }
      mesh.points.push_back(p);
    } else if (tag == "f") {
      Fan fan(mesh);
      for (auto corner = line.word(); !corner.empty(); corner = line.word()) {
        // `i`, `i/j`, `i//k` or `i/j/k`: only the leading vertex index matters.
        std::int64_t i = 0;
        if (!Scanner(corner).parse(i) || i == 0) failHere("invalid face index");
        // 1-based, or negative: relative to the vertices read so far. Too
        // large indices are caught by readMesh() once all vertices are known.
        i = i > 0 ? i - 1 : static_cast<std::int64_t>(mesh.points.size()) + i;
        if (i < 0 || i > std::numeric_limits<Index>::max()) failHere("face index out of range");
        fan.add(static_cast<Index>(i));
      }
    }
  }
  return mesh;
}

// --- OFF ---------------------------------------------------------------------

TriMesh readOFF(std::string_view data) {
  Scanner in(data);
  const auto skipComments = [&] {
    while (!in.atEnd() && in.rest().front() == '#') in.line();
  };

  skipComments();
  if (in.word() != "OFF") fail("OFF: file does not start with 'OFF' (variants such as COFF are not supported)");

  // The counts (vertices, faces, edges) may follow on the same line or the next.
  skipComments();
  std::size_t pointCount = 0, faceCount = 0;
  if (!(in.parse(pointCount) && in.parse(faceCount))) fail("OFF: missing vertex and face counts");
  in.line();  // the edge count is of no use

  TriMesh mesh;
  mesh.points.reserve(reservable(pointCount, in.rest().size()));
  mesh.triangles.reserve(reservable(faceCount, in.rest().size()));

  for (std::size_t i = 0; i < pointCount; ++i) {
    skipComments();
    Vec3 p;
    if (!(in.parse(p.x()) && in.parse(p.y()) && in.parse(p.z()))) {
      fail("OFF: expected " + std::to_string(pointCount) + " vertices, found " + std::to_string(i));
    }
    mesh.points.push_back(p);
  }
  for (std::size_t i = 0; i < faceCount; ++i) {
    skipComments();
    std::size_t corners = 0;
    if (!in.parse(corners)) {
      fail("OFF: expected " + std::to_string(faceCount) + " faces, found " + std::to_string(i));
    }
    Fan fan(mesh);
    for (std::size_t c = 0; c < corners; ++c) {
      Index index = 0;
      if (!in.parse(index)) fail("OFF: invalid vertex index in face " + std::to_string(i));
      fan.add(index);
    }
    in.line();  // an optional colour may follow the indices
  }
  return mesh;
}

// --- PLY ---------------------------------------------------------------------

enum class Scalar { Int8, UInt8, Int16, UInt16, Int32, UInt32, Float32, Float64 };

Scalar scalarType(std::string_view name) {
  static constexpr std::pair<std::string_view, Scalar> kNames[] = {
      {"char", Scalar::Int8},      {"int8", Scalar::Int8},       {"uchar", Scalar::UInt8},
      {"uint8", Scalar::UInt8},    {"short", Scalar::Int16},     {"int16", Scalar::Int16},
      {"ushort", Scalar::UInt16},  {"uint16", Scalar::UInt16},   {"int", Scalar::Int32},
      {"int32", Scalar::Int32},    {"uint", Scalar::UInt32},     {"uint32", Scalar::UInt32},
      {"float", Scalar::Float32},  {"float32", Scalar::Float32}, {"double", Scalar::Float64},
      {"float64", Scalar::Float64}};
  for (const auto& [typeName, type] : kNames) {
    if (name == typeName) return type;
  }
  fail("PLY: unknown property type '" + std::string(name) + "'");
}

struct PlyProperty {
  Scalar type = Scalar::Float32;     // of the value, or of the items of a list
  bool isList = false;
  Scalar countType = Scalar::UInt8;  // of the length prefix of a list
  int coordinate = -1;               // 0, 1, 2 for the properties x, y, z
  bool isIndices = false;            // the list of vertex indices of a face
};

struct PlyElement {
  std::string_view name;
  std::size_t count = 0;
  std::vector<PlyProperty> properties;
};

/// The values of a PLY body in file order, ASCII or binary alike, widened to
/// double (which represents every PLY scalar type exactly).
class PlyValues {
 public:
  /// `order` is the byte order of a binary body; ignored if `ascii`.
  PlyValues(std::string_view body, bool ascii, std::endian order)
      : text_(body), bytes_(body), ascii_(ascii), order_(order) {}

  /// Number of bytes not yet consumed (an upper bound for ASCII).
  std::size_t remaining() const { return ascii_ ? text_.rest().size() : bytes_.size(); }

  double next(Scalar type) {
    if (ascii_) {
      double value = 0;
      if (!text_.parse(value)) fail("PLY: unexpected end of data, or not a number");
      return value;
    }
    switch (type) {
      case Scalar::Int8: return take<std::int8_t>();
      case Scalar::UInt8: return take<std::uint8_t>();
      case Scalar::Int16: return take<std::int16_t>();
      case Scalar::UInt16: return take<std::uint16_t>();
      case Scalar::Int32: return take<std::int32_t>();
      case Scalar::UInt32: return take<std::uint32_t>();
      case Scalar::Float32: return take<float>();
      case Scalar::Float64: return take<double>();
    }
    return 0;  // unreachable
  }

 private:
  template <class T>
  double take() {
    if (bytes_.size() < sizeof(T)) fail("PLY: unexpected end of data");
    const T value = detail::load<T>(bytes_.data(), order_);
    bytes_.remove_prefix(sizeof(T));
    return static_cast<double>(value);
  }

  Scanner text_;            // cursor if ascii_
  std::string_view bytes_;  // cursor otherwise
  bool ascii_;
  std::endian order_;
};

TriMesh readPLY(std::string_view data) {
  Scanner file(data);
  if (Scanner(file.line()).word() != "ply") fail("PLY: file does not start with 'ply'");

  // Header: the storage format, then the elements with their properties in
  // the order in which they are stored in the body.
  std::string_view storage;
  std::vector<PlyElement> elements;
  for (;;) {
    if (file.rest().empty()) fail("PLY: header is not terminated by 'end_header'");
    Scanner line(file.line());
    const std::string_view keyword = line.word();
    if (keyword == "end_header") break;
    if (keyword == "format") {
      storage = line.word();
    } else if (keyword == "element") {
      PlyElement element;
      element.name = line.word();
      if (!line.parse(element.count)) fail("PLY: invalid element declaration");
      elements.push_back(std::move(element));
    } else if (keyword == "property") {
      if (elements.empty()) fail("PLY: property declared before any element");
      PlyProperty property;
      std::string_view type = line.word();
      if (type == "list") {
        property.isList = true;
        property.countType = scalarType(line.word());
        type = line.word();
      }
      property.type = scalarType(type);
      const std::string_view name = line.word();
      if (property.isList) {
        property.isIndices = name == "vertex_indices" || name == "vertex_index";
      } else if (name == "x" || name == "y" || name == "z") {
        property.coordinate = name.front() - 'x';
      }
      elements.back().properties.push_back(property);
    }  // `comment`, `obj_info` and unknown keywords are skipped
  }

  const bool ascii = storage == "ascii";
  if (!ascii && storage != "binary_little_endian" && storage != "binary_big_endian") {
    fail("PLY: missing or unknown format '" + std::string(storage) + "'");
  }
  PlyValues values(file.rest(), ascii,
                   storage == "binary_big_endian" ? std::endian::big : std::endian::little);

  TriMesh mesh;
  for (const PlyElement& element : elements) {
    const bool isVertex = element.name == "vertex";
    const bool isFace = element.name == "face";
    if (isVertex) {
      // Each of x, y and z exactly once (a second "x" must not stand in for a missing "z").
      std::array<int, 3> found{};
      for (const PlyProperty& property : element.properties)
        if (property.coordinate >= 0) ++found[std::size_t(property.coordinate)];
      if (found != std::array<int, 3>{1, 1, 1}) fail("PLY: the vertex element needs properties x, y and z, once each");
      mesh.points.reserve(reservable(element.count, values.remaining()));
    } else if (isFace) {
      mesh.triangles.reserve(reservable(element.count, values.remaining()));
    }

    // Elements of no interest are read all the same: lists make their size
    // unknown in advance, so reading is the only way to skip them. Every
    // iteration consumes data (or throws), which bounds a corrupt count;
    // an element without properties has nothing to consume.
    if (element.properties.empty()) continue;
    for (std::size_t i = 0; i < element.count; ++i) {
      Vec3 point = Vec3::Zero();
      for (const PlyProperty& property : element.properties) {
        if (!property.isList) {
          const double value = values.next(property.type);
          if (property.coordinate >= 0) point[property.coordinate] = value;
          continue;
        }
        const Index length = toIndex(values.next(property.countType), "PLY");
        Fan fan(mesh);
        for (Index k = 0; k < length; ++k) {
          const double item = values.next(property.type);
          if (isFace && property.isIndices) fan.add(toIndex(item, "PLY"));
        }
      }
      if (isVertex) mesh.points.push_back(point);
    }
  }
  return mesh;
}

// --- STL ---------------------------------------------------------------------

constexpr std::size_t kStlHeaderSize = 84;  // 80 bytes of comment + triangle count
constexpr std::size_t kStlFacetSize = 50;   // normal + 3 corners as float32, 2 attribute bytes

/// Turns a triangle soup (three corners per triangle) into an indexed mesh:
/// corners at equal positions become one vertex, triangles with two equal
/// vertices are dropped. O(n) expected.
TriMesh weld(const std::vector<Vec3>& corners) {
  const auto hash = [](const Vec3& p) {
    std::uint64_t h = 0;
    for (const double x : p) {
      // -0.0 equals 0.0 and so must hash alike. The shift folds the high
      // bits, which hold most of the information of a double, into the low
      // bits used as the table index.
      h = (h ^ std::bit_cast<std::uint64_t>(x == 0 ? 0.0 : x)) * 0x9E3779B97F4A7C15ull;
      h ^= h >> 32;
    }
    return static_cast<std::size_t>(h);
  };

  // Open addressing with linear probing; a slot holds a vertex index. Sized
  // for the worst case (no two corners equal) at a load factor below 1/2.
  constexpr Index kEmpty = std::numeric_limits<Index>::max();
  std::vector<Index> table(std::bit_ceil(2 * corners.size() + 1), kEmpty);
  const std::size_t mask = table.size() - 1;

  TriMesh mesh;
  mesh.points.reserve(corners.size() / 4);  // closed surfaces: 6 corners per vertex
  mesh.triangles.reserve(corners.size() / 3);
  std::array<Index, 3> triangle{};
  for (std::size_t c = 0; c < corners.size(); ++c) {
    const Vec3& p = corners[c];
    std::size_t slot = hash(p) & mask;
    while (table[slot] != kEmpty && mesh.points[table[slot]] != p) slot = (slot + 1) & mask;
    if (table[slot] == kEmpty) {
      table[slot] = static_cast<Index>(mesh.points.size());
      mesh.points.push_back(p);
    }
    triangle[c % 3] = table[slot];
    if (c % 3 == 2 && triangle[0] != triangle[1] && triangle[1] != triangle[2] &&
        triangle[2] != triangle[0]) {
      mesh.triangles.push_back(triangle);
    }
  }
  return mesh;
}

TriMesh readSTL(std::string_view data) {
  // "solid" at the start should mean ASCII, but binary files with such a
  // header exist. The binary layout fixes the file size, which is the
  // reliable test; only if it fails does the keyword decide.
  const std::size_t facetCount =
      data.size() >= kStlHeaderSize ? detail::load<std::uint32_t>(data.data() + 80, std::endian::little) : 0;
  const std::uint64_t binarySize = kStlHeaderSize + std::uint64_t{kStlFacetSize} * facetCount;
  const bool isBinary = data.size() >= kStlHeaderSize &&
                        (binarySize == data.size() || Scanner(data).word() != "solid");

  std::vector<Vec3> corners;
  if (isBinary) {
    if (binarySize > data.size()) {
      fail("STL: file is truncated (header announces " + std::to_string(facetCount) + " triangles)");
    }
    corners.reserve(3 * facetCount);
    const char* facet = data.data() + kStlHeaderSize;
    for (std::size_t i = 0; i < facetCount; ++i, facet += kStlFacetSize) {
      for (int c = 1; c <= 3; ++c) {  // c = 0 is the normal
        const auto coordinate = [&](int axis) {
          return static_cast<double>(detail::load<float>(facet + 12 * c + 4 * axis, std::endian::little));
        };
        corners.emplace_back(coordinate(0), coordinate(1), coordinate(2));
      }
    }
  } else {
    // Only the `vertex x y z` records matter; three in a row form a triangle.
    corners.reserve(data.size() / 64);  // a facet takes some 200 bytes
    Scanner in(data);
    for (auto word = in.word(); !word.empty(); word = in.word()) {
      if (word != "vertex") continue;
      Vec3 p;
      if (!(in.parse(p.x()) && in.parse(p.y()) && in.parse(p.z()))) {
        fail("STL: expected three coordinates after 'vertex'");
      }
      corners.push_back(p);
    }
    if (corners.size() % 3 != 0) fail("STL: number of vertices is not a multiple of three");
  }
  return weld(corners);
}

}  // namespace

std::string formatOf(std::string_view filename) {
  const std::size_t dot = filename.find_last_of("./\\");
  if (dot == std::string_view::npos || filename[dot] != '.') return {};
  std::string format(filename.substr(dot + 1));
  // Extensions are ASCII; bytes of other characters are left alone.
  for (char& c : format) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return format;
}

bool isMeshFormat(std::string_view format) {
  return format == "obj" || format == "ply" || format == "stl" || format == "off";
}

TriMesh readMesh(std::string_view data, std::string_view format) {
  TriMesh mesh;
  if (format == "obj") {
    mesh = readOBJ(data);
  } else if (format == "ply") {
    mesh = readPLY(data);
  } else if (format == "stl") {
    mesh = readSTL(data);
  } else if (format == "off") {
    mesh = readOFF(data);
  } else {
    fail("unsupported mesh format '" + std::string(format) + "' (expected obj, ply, stl or off)");
  }

  if (mesh.triangles.empty()) fail("the file contains no triangles");
  // Infinite or not-a-number coordinates (a binary file can hold them, a text
  // file can overflow) would leave the mesh without bounds or normals.
  for (std::size_t i = 0; i < mesh.points.size(); ++i) {
    if (!mesh.points[i].allFinite()) fail("vertex " + std::to_string(i) + " has a coordinate that is not a finite number");
  }
  for (const auto& triangle : mesh.triangles) {
    for (const Index i : triangle) {
      if (i >= mesh.points.size()) {
        fail("a face refers to vertex " + std::to_string(i) + ", but the file has only " +
             std::to_string(mesh.points.size()) + " vertices");
      }
    }
  }
  return mesh;
}

std::string writeOBJ(const TriMesh& mesh) {
  std::string out;
  out.reserve(32 * mesh.points.size() + 24 * mesh.triangles.size());
  for (const Vec3& p : mesh.points) {
    out += 'v';
    for (const double x : p) {
      out += ' ';
      detail::appendNumber(out, x);
    }
    out += '\n';
  }
  for (const auto& triangle : mesh.triangles) {
    out += 'f';
    for (const Index i : triangle) {
      out += ' ';
      out += std::to_string(std::uint64_t{i} + 1);  // OBJ counts from 1
    }
    out += '\n';
  }
  return out;
}

std::string writeSTL(const TriMesh& mesh) {
  std::string out;
  out.reserve(kStlHeaderSize + kStlFacetSize * mesh.triangles.size());
  // The 80-byte comment must not begin with "solid", the mark of ASCII files.
  out = "binary STL";
  out.resize(80, '\0');
  detail::store(out, static_cast<std::uint32_t>(mesh.triangles.size()), std::endian::little);

  const auto append = [&](const Vec3& v) {
    for (const double x : v) detail::store(out, static_cast<float>(x), std::endian::little);
  };
  for (const auto& triangle : mesh.triangles) {
    const Vec3& a = mesh.points[triangle[0]];
    const Vec3& b = mesh.points[triangle[1]];
    const Vec3& c = mesh.points[triangle[2]];
    append((b - a).cross(c - a).normalized());  // zero for a degenerate triangle
    append(a);
    append(b);
    append(c);
    detail::store(out, std::uint16_t{0}, std::endian::little);  // attribute byte count
  }
  return out;
}

}  // namespace af
