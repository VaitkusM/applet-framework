#include "af/geom/mesh_io.hh"

#include "shapes.hh"

#include <doctest.h>

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>

using namespace af;

namespace {

using Triangles = std::vector<std::array<Index, 3>>;

/// Appends the bytes of `value` in the requested byte order.
template <class T>
void put(std::string& out, T value, std::endian order = std::endian::little) {
  char bytes[sizeof(T)];
  std::memcpy(bytes, &value, sizeof(T));
  if (order != std::endian::native) std::reverse(bytes, bytes + sizeof(T));
  out.append(bytes, sizeof(T));
}

/// Checks that readMesh() rejects `data` with an af::Error.
void checkRejected(const std::string& data, const char* format) {
  CAPTURE(data);
  CHECK_THROWS_AS(readMesh(data, format), Error);
}

/// A unit square in the z = 0 plane, as two triangles.
void checkIsSquare(const TriMesh& mesh) {
  REQUIRE(mesh.points.size() == 4);
  CHECK(mesh.points[0] == Vec3(0, 0, 0));
  CHECK(mesh.points[1] == Vec3(1, 0, 0));
  CHECK(mesh.points[2] == Vec3(1, 1, 0));
  CHECK(mesh.points[3] == Vec3(0, 1, 0));
  CHECK(mesh.triangles == Triangles{{0, 1, 2}, {0, 2, 3}});
}

}  // namespace

TEST_CASE("formatOf and isMeshFormat") {
  CHECK(formatOf("bunny.obj") == "obj");
  CHECK(formatOf("models/Bunny.PLY") == "ply");
  CHECK(formatOf("a.b/part.v2.Stl") == "stl");
  CHECK(formatOf("patch.bzr") == "bzr");
  CHECK(formatOf("README") == "");
  CHECK(formatOf("dir.d/README") == "");
  CHECK(formatOf("C:\\data.x\\file") == "");
  CHECK(formatOf("") == "");

  for (const char* format : {"obj", "ply", "stl", "off"}) CHECK(isMeshFormat(format));
  for (const char* format : {"bzr", "OBJ", "", "png"}) CHECK_FALSE(isMeshFormat(format));
}

TEST_CASE("readMesh rejects unknown formats") {
  CHECK_THROWS_WITH_AS(readMesh("v 0 0 0", "xyz"), doctest::Contains("xyz"), Error);
}

// --- OBJ ---------------------------------------------------------------------

TEST_CASE("OBJ: vertices, all face index forms, ignored records") {
  const TriMesh mesh = readMesh(
      "# a comment\n"
      "mtllib scene.mtl\n"
      "o square\n"
      "v 0 0 0\n"
      "v 1.0 0 0 1.0\n"         // with w
      "v 1 1 0 0.5 0.5 0.5\n"   // with colour
      "v 0e0 +1 -0.0\n"
      "v 5 5 5\n"
      "vt 0 0\n"
      "vn 0 0 1\n"
      "s off\n"
      "f 1 2 3\n"
      "f 1/1 3/1 4/1\n"
      "f 1//1 2//1 5//1\n"
      "f 2/1/1 3/1/1 5/1/1\n"
      "l 1 2\n",
      "obj");
  REQUIRE(mesh.points.size() == 5);
  CHECK(mesh.points[1] == Vec3(1, 0, 0));
  CHECK(mesh.points[2] == Vec3(1, 1, 0));
  CHECK(mesh.points[3] == Vec3(0, 1, 0));
  CHECK(mesh.triangles == Triangles{{0, 1, 2}, {0, 2, 3}, {0, 1, 4}, {1, 2, 4}});
}

TEST_CASE("OBJ: negative indices are relative to the vertices read so far") {
  const TriMesh mesh = readMesh(
      "v 0 0 0\nv 1 0 0\nv 0 1 0\n"
      "f -3 -2 -1\n"
      "v 0 0 1\n"
      "f -1 -4 -3/7/7\n",
      "obj");
  CHECK(mesh.triangles == Triangles{{0, 1, 2}, {3, 0, 1}});
}

TEST_CASE("OBJ: polygons become fans; CRLF, tabs and trailing blanks are fine") {
  const TriMesh mesh = readMesh(
      "v 0 0 0\r\n"
      "v\t1 0 0  \r\n"
      "  v 1 1 0\r\n"
      "v 0.5 1.5 0\r\n"
      "v 0 1 0\r\n"
      "\r\n"
      "f 1 2 3 4 5 \t\r\n"
      "f 1 2\r\n",  // not a polygon: ignored
      "obj");
  CHECK(mesh.points.size() == 5);
  CHECK(mesh.points[3] == Vec3(0.5, 1.5, 0));
  CHECK(mesh.triangles == Triangles{{0, 1, 2}, {0, 2, 3}, {0, 3, 4}});
}

TEST_CASE("OBJ: number syntax") {
  const TriMesh mesh = readMesh(
      "v 1e3 -2.5E-1 .5\n"
      "v 0.1 123456789.123456789 1.7976931348623157e308\n"
      "v 3. -0 4.9e-324\n"
      "f 1 2 3\n",
      "obj");
  CHECK(mesh.points[0] == Vec3(1000, -0.25, 0.5));
  CHECK(mesh.points[1] == Vec3(0.1, 123456789.123456789, 1.7976931348623157e308));
  CHECK(mesh.points[2] == Vec3(3, 0, 4.9e-324));
}

TEST_CASE("OBJ: malformed input") {
  checkRejected("", "obj");
  checkRejected("v 0 0 0\nv 1 0 0\nv 0 1 0\n", "obj");            // no faces
  checkRejected("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 4\n", "obj");   // index too large
  checkRejected("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 -4\n", "obj");  // relative index too far back
  checkRejected("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 0 1 2\n", "obj");   // indices start at 1
  checkRejected("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 x\n", "obj");
  checkRejected("v 0 0\nf 1 1 1\n", "obj");
  checkRejected("v 0 zero 0\nf 1 1 1\n", "obj");
  CHECK_THROWS_WITH_AS(readMesh("v 0 0 0\nv 1 0\n", "obj"), doctest::Contains("line 2"), Error);
}

// --- OFF ---------------------------------------------------------------------

TEST_CASE("OFF: triangles and polygons") {
  checkIsSquare(readMesh("OFF\n4 1 4\n0 0 0\n1 0 0\n1 1 0\n0 1 0\n4 0 1 2 3\n", "off"));
  checkIsSquare(readMesh("OFF\n4 2 5\n0 0 0\n1 0 0\n1 1 0\n0 1 0\n3 0 1 2\n3 0 2 3\n", "off"));
}

TEST_CASE("OFF: counts on the first line, comments, colours, CRLF") {
  checkIsSquare(readMesh("OFF 4 2 0\n0 0 0\n1 0 0\n1 1 0\n0 1 0\n3 0 1 2\n3 0 2 3", "off"));
  checkIsSquare(readMesh(
      "# exported by a tool\r\n"
      "OFF\r\n"
      "# vertices faces edges\r\n"
      "4 2 0\r\n"
      "0 0 0\r\n"
      "1 0 0 # second\r\n"
      "\r\n"
      "1 1 0\r\n"
      "0 1 0\r\n"
      "# faces\r\n"
      "3 0 1 2 255 0 0\r\n"
      "3 0 2 3 0.5 0.5 0.5 1.0\r\n",
      "off"));
}

TEST_CASE("OFF: malformed input") {
  checkRejected("", "off");
  checkRejected("COFF\n3 1 0\n0 0 0 1 1 1 1\n1 0 0 1 1 1 1\n0 1 0 1 1 1 1\n3 0 1 2\n", "off");
  checkRejected("OFF\n", "off");
  checkRejected("OFF\n3 1 0\n0 0 0\n1 0 0\n", "off");                    // vertices missing
  checkRejected("OFF\n3 2 0\n0 0 0\n1 0 0\n0 1 0\n3 0 1 2\n", "off");    // face missing
  checkRejected("OFF\n3 1 0\n0 0 0\n1 0 0\n0 1 0\n3 0 1\n", "off");      // index missing
  checkRejected("OFF\n3 1 0\n0 0 0\n1 0 0\n0 1 0\n3 0 1 3\n", "off");    // index out of range
  checkRejected("OFF\n3 1 0\n0 0 0\n1 0 0\n0 1 0\n3 0 1 -1\n", "off");
  checkRejected("OFF\n3 0 0\n0 0 0\n1 0 0\n0 1 0\n", "off");             // no faces
  checkRejected("OFF\n4000000000 4000000000 0\n0 0 0\n", "off");         // absurd counts
}

// --- PLY ---------------------------------------------------------------------

TEST_CASE("PLY: ASCII") {
  checkIsSquare(readMesh(
      "ply\n"
      "format ascii 1.0\n"
      "comment made by hand\n"
      "element vertex 4\n"
      "property float x\n"
      "property float y\n"
      "property float z\n"
      "element face 2\n"
      "property list uchar int vertex_indices\n"
      "end_header\n"
      "0 0 0\n1 0 0\n1 1 0\n0 1 0\n"
      "3 0 1 2\n3 0 2 3\n",
      "ply"));
}

TEST_CASE("PLY: ASCII with extra properties, extra elements, polygons and CRLF") {
  checkIsSquare(readMesh(
      "ply\r\n"
      "format ascii 1.0\r\n"
      "obj_info anything\r\n"
      "element material 2\r\n"            // an element before the vertices
      "property uchar red\r\n"
      "property list uchar float params\r\n"
      "element vertex 4\r\n"
      "property double z\r\n"             // coordinates in unusual order
      "property uchar red\r\n"
      "property double x\r\n"
      "property list uchar int neighbours\r\n"
      "property double y\r\n"
      "element face 1\r\n"
      "property uchar flags\r\n"
      "property list uint uint vertex_index\r\n"
      "property list uchar float texcoord\r\n"
      "element edge 1\r\n"
      "property int vertex1\r\n"
      "property int vertex2\r\n"
      "end_header\r\n"
      "255 2 0.5 0.25\r\n"
      "0 0\r\n"
      "0 10 0 2 1 3 0\r\n"
      "0 20 1 0 0\r\n"
      "0 30 1 1 2 1\r\n"
      "0 40 0 3 0 1 2 1\r\n"
      "7 4 0 1 2 3 2 0.5 0.5\r\n"
      "0 1\r\n",
      "ply"));
}

namespace {

/// A binary PLY of the unit square with assorted property types, an unused
/// leading element and a list property among the vertex properties.
std::string binarySquarePLY(std::endian order) {
  std::string ply =
      "ply\n"
      "format " + std::string(order == std::endian::little ? "binary_little_endian" : "binary_big_endian") + " 1.0\n"
      "element extra 2\n"
      "property short a\n"
      "property list uchar ushort b\n"
      "element vertex 4\n"
      "property float x\n"
      "property double y\n"
      "property short z\n"
      "property uchar red\n"
      "property list uchar char tags\n"
      "element face 2\n"
      "property char flag\n"
      "property list ushort uint vertex_indices\n"
      "end_header\n";
  // extra: {a, b[]} twice
  put<std::int16_t>(ply, -7, order);
  put<std::uint8_t>(ply, 2, order);
  put<std::uint16_t>(ply, 500, order);
  put<std::uint16_t>(ply, 600, order);
  put<std::int16_t>(ply, 8, order);
  put<std::uint8_t>(ply, 0, order);
  // vertices: {x, y, z, red, tags[]}
  const double square[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
  for (int v = 0; v < 4; ++v) {
    put<float>(ply, static_cast<float>(square[v][0]), order);
    put<double>(ply, square[v][1], order);
    put<std::int16_t>(ply, 0, order);
    put<std::uint8_t>(ply, 200, order);
    put<std::uint8_t>(ply, static_cast<std::uint8_t>(v % 2), order);
    if (v % 2) put<std::int8_t>(ply, -1, order);
  }
  // faces: {flag, vertex_indices[]}
  for (const auto& t : Triangles{{0, 1, 2}, {0, 2, 3}}) {
    put<std::int8_t>(ply, 1, order);
    put<std::uint16_t>(ply, 3, order);
    for (const Index i : t) put<std::uint32_t>(ply, i, order);
  }
  return ply;
}

}  // namespace

TEST_CASE("PLY: binary, both byte orders") {
  checkIsSquare(readMesh(binarySquarePLY(std::endian::little), "ply"));
  checkIsSquare(readMesh(binarySquarePLY(std::endian::big), "ply"));
}

TEST_CASE("PLY: binary values keep their precision and sign") {
  std::string ply =
      "ply\nformat binary_little_endian 1.0\n"
      "element vertex 3\nproperty double x\nproperty float y\nproperty int z\n"
      "element face 1\nproperty list uchar uchar vertex_indices\nend_header\n";
  for (int v = 0; v < 3; ++v) {
    put<double>(ply, 0.1 + v);
    put<float>(ply, -1.5f * static_cast<float>(v));
    put<std::int32_t>(ply, -100000 * v);
  }
  put<std::uint8_t>(ply, 3);
  for (const std::uint8_t i : {2, 1, 0}) put<std::uint8_t>(ply, i);

  const TriMesh mesh = readMesh(ply, "ply");
  REQUIRE(mesh.points.size() == 3);
  CHECK(mesh.points[2] == Vec3(2.1, -3, -200000));
  CHECK(mesh.triangles == Triangles{{2, 1, 0}});
}

TEST_CASE("PLY: malformed input") {
  const std::string header =
      "ply\nformat ascii 1.0\nelement vertex 3\nproperty float x\nproperty float y\nproperty float z\n"
      "element face 1\nproperty list uchar int vertex_indices\nend_header\n";
  CHECK_NOTHROW(readMesh(header + "0 0 0 1 0 0 0 1 0 3 0 1 2", "ply"));

  checkRejected("", "ply");
  checkRejected("plain text", "ply");
  checkRejected("ply\nformat ascii 1.0\nelement vertex 3\n", "ply");  // no end_header
  checkRejected("ply\nelement vertex 0\nend_header\n", "ply");        // no format
  checkRejected("ply\nformat ascii 1.0\nelement vertex 1\nproperty quad x\nend_header\n", "ply");
  checkRejected("ply\nformat ascii 1.0\nproperty float x\nend_header\n", "ply");
  checkRejected("ply\nformat ascii 1.0\nelement vertex 1\nproperty float x\nproperty float y\nend_header\n0 0\n",
                "ply");                                                // no z
  // A second x does not stand in for z.
  checkRejected("ply\nformat ascii 1.0\nelement vertex 3\nproperty float x\nproperty float x\nproperty float y\n"
                "element face 1\nproperty list uchar int vertex_indices\nend_header\n0 0 0 1 0 0 0 1 0 3 0 1 2",
                "ply");
  checkRejected(header + "0 0 0 1 0 0 0 1 0", "ply");                  // face missing
  checkRejected(header + "0 0 0 1 0 0 0 1", "ply");                    // vertex truncated
  checkRejected(header + "0 0 0 1 0 0 0 1 0 3 0 1", "ply");            // index missing
  checkRejected(header + "0 0 0 1 0 0 0 1 0 3 0 1 3", "ply");          // index out of range
  checkRejected(header + "0 0 0 1 0 0 0 1 0 3 0 1 -1", "ply");
  checkRejected(header + "0 0 0 1 0 0 0 1 0 2 0 1", "ply");            // no triangle

  // Binary: cut off inside the faces, inside the vertices, and right after the header.
  const std::string binary = binarySquarePLY(std::endian::little);
  checkRejected(binary.substr(0, binary.size() - 1), "ply");
  checkRejected(binary.substr(0, binary.size() - 40), "ply");
  checkRejected(binary.substr(0, binary.find("end_header\n") + 11), "ply");

  // A corrupt element count must fail cleanly rather than allocate or loop.
  checkRejected("ply\nformat binary_little_endian 1.0\nelement vertex 4000000000\n"
                "property float x\nproperty float y\nproperty float z\nend_header\nabcdefghijkl",
                "ply");
  checkRejected("ply\nformat ascii 1.0\nelement nothing 4000000000\nend_header\n", "ply");
}

// --- STL ---------------------------------------------------------------------

namespace {

/// A binary STL with the given 80-byte header text and triangle soup.
std::string binarySTL(std::string header, const std::vector<std::array<Vec3, 3>>& facets) {
  header.resize(80, ' ');
  put<std::uint32_t>(header, static_cast<std::uint32_t>(facets.size()));
  for (const auto& facet : facets) {
    for (int i = 0; i < 3; ++i) put<float>(header, 0.0f);  // normal: readers must not rely on it
    for (const Vec3& p : facet) {
      for (int axis = 0; axis < 3; ++axis) put<float>(header, static_cast<float>(p[axis]));
    }
    put<std::uint16_t>(header, 0);
  }
  return header;
}

const std::vector<std::array<Vec3, 3>> kSquareFacets = {
    {{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}}},
    {{{0, 0, 0}, {1, 1, 0}, {0, 1, 0}}},
};

}  // namespace

TEST_CASE("STL: binary files are welded") {
  checkIsSquare(readMesh(binarySTL("made by a test", kSquareFacets), "stl"));
}

TEST_CASE("STL: a binary file may start with 'solid'") {
  checkIsSquare(readMesh(binarySTL("solid but binary", kSquareFacets), "stl"));
}

TEST_CASE("STL: ASCII") {
  checkIsSquare(readMesh(
      "solid square\r\n"
      "  facet normal 0 0 1\r\n"
      "    outer loop\r\n"
      "      vertex 0 0 0\r\n"
      "      vertex 1.0 0.0 0.0\r\n"
      "      vertex 1 1 0\r\n"
      "    endloop\r\n"
      "  endfacet\r\n"
      "  facet normal 0.0e+00 0.0e+00 1.0e+00\r\n"
      "    outer loop\r\n"
      "      vertex 0.0e+00 -0.0e+00 0.0e+00\r\n"  // -0 welds with 0
      "      vertex 1.0e+00 1.0e+00 0.0e+00\r\n"
      "      vertex 0 1 0\r\n"
      "    endloop\r\n"
      "  endfacet\r\n"
      "endsolid square\r\n",
      "stl"));
}

TEST_CASE("STL: degenerate triangles are dropped") {
  auto facets = kSquareFacets;
  facets.insert(facets.begin() + 1, std::array<Vec3, 3>{Vec3(1, 0, 0), Vec3(1, 0, 0), Vec3(1, 1, 0)});
  checkIsSquare(readMesh(binarySTL("", facets), "stl"));
}

TEST_CASE("STL: welding a closed surface") {
  const TriMesh sphere = test::icosphere(3, 1.0);
  const TriMesh welded = readMesh(writeSTL(sphere), "stl");
  CHECK(welded.points.size() == sphere.points.size());
  CHECK(welded.triangles.size() == sphere.triangles.size());
}

TEST_CASE("STL: malformed input") {
  checkRejected("", "stl");
  checkRejected("solid empty\nendsolid empty\n", "stl");
  checkRejected("solid s\nfacet normal 0 0 1\nouter loop\nvertex 0 0 0\nvertex 1 0 0\nendloop\nendfacet\nendsolid\n",
                "stl");  // two vertices
  checkRejected("solid s\nfacet normal 0 0 1\nouter loop\nvertex 0 0 0\nvertex 1 0 0\nvertex 0 one 0\n", "stl");
  const std::string binary = binarySTL("binary", kSquareFacets);
  checkRejected(binary.substr(0, binary.size() - 1), "stl");   // truncated
  checkRejected(binary.substr(0, 84), "stl");
  checkRejected(binarySTL("no facets", {}), "stl");
  checkRejected("garbage that is neither", "stl");
}

// --- Writers -----------------------------------------------------------------

TEST_CASE("writeOBJ output") {
  const TriMesh mesh{{{0, 0.5, -1}, {1, 0, 0}, {0, 1e-7, 0}}, {{0, 1, 2}}};
  CHECK(writeOBJ(mesh) == "v 0 0.5 -1\nv 1 0 0\nv 0 1e-07 0\nf 1 2 3\n");
}

TEST_CASE("OBJ round trip is exact") {
  TriMesh mesh = test::icosphere(2, 1.0 / 3.0);
  mesh.points[0] = Vec3(1e-300, -1.0 / 3.0, 123456789.123456789);
  const TriMesh copy = readMesh(writeOBJ(mesh), "obj");
  CHECK(copy.points == mesh.points);
  CHECK(copy.triangles == mesh.triangles);
}

TEST_CASE("STL round trip") {
  // Coordinates that single precision represents exactly, so that nothing is lost.
  const TriMesh mesh = test::cube();
  const std::string stl = writeSTL(mesh);
  CHECK(stl.size() == 84 + 50 * mesh.triangles.size());

  // Facet normals are written (first facet: the bottom, facing -z).
  float normal[3];
  std::memcpy(normal, stl.data() + 84, sizeof normal);
  if (std::endian::native == std::endian::little) {
    CHECK(normal[0] == 0);
    CHECK(normal[1] == 0);
    CHECK(normal[2] == -1);
  }

  // Welding numbers the vertices in order of first use, so compare positions.
  const TriMesh copy = readMesh(stl, "stl");
  CHECK(copy.points.size() == mesh.points.size());
  REQUIRE(copy.triangles.size() == mesh.triangles.size());
  for (std::size_t t = 0; t < mesh.triangles.size(); ++t) {
    for (int c = 0; c < 3; ++c) {
      CHECK(copy.points[copy.triangles[t][c]] == mesh.points[mesh.triangles[t][c]]);
    }
  }
}

TEST_CASE("coordinates that are not finite numbers are rejected, in every format") {
  // Text: a number that overflows to infinity.
  checkRejected("v 0 0 0\nv 1e999 0 0\nv 0 1 0\nf 1 2 3\n", "obj");
  checkRejected("OFF\n3 1 0\n0 0 0\n1 0 0\n0 -1e999 0\n3 0 1 2\n", "off");
  checkRejected("ply\nformat ascii 1.0\nelement vertex 3\nproperty float x\nproperty float y\nproperty float z\n"
                "element face 1\nproperty list uchar int vertex_indices\nend_header\n0 0 0 1e999 0 0 0 1 0 3 0 1 2",
                "ply");
  // Binary: the bits of a NaN and of an infinity.
  for (const float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
    TriMesh mesh;
    mesh.points = {Vec3(0, 0, 0), Vec3(1, 0, 0), Vec3(0, 1, 0)};
    mesh.triangles = {{0, 1, 2}};
    std::string stl = writeSTL(mesh);
    REQUIRE_NOTHROW(readMesh(stl, "stl"));
    std::memcpy(stl.data() + 80 + 4 + 12 + 12, &bad, sizeof bad);  // x of the second corner
    checkRejected(stl, "stl");
  }
  // The same files with finite numbers load.
  CHECK_NOTHROW(readMesh("v 0 0 0\nv 1e300 0 0\nv 0 1 0\nf 1 2 3\n", "obj"));
}

TEST_CASE("a corrupt count does not reserve memory for records that cannot be there") {
  // Counts in the billions with a few bytes of data: rejected, not allocated.
  checkRejected("OFF\n4000000000 4000000000 0\n0 0 0\n", "off");
  checkRejected("ply\nformat ascii 1.0\nelement vertex 4000000000\nproperty float x\nproperty float y\n"
                "property float z\nelement face 4000000000\nproperty list uchar int vertex_indices\nend_header\n0 0 0\n",
                "ply");
}
