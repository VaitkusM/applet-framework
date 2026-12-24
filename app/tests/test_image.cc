// Pictures: decoding, encoding, and the orientation that cameras record.
#include <af/image.hh>

#include <doctest.h>

#include <string>

namespace {

// A 16 x 8 JPEG: the left half red, the right half blue (two blocks, so the
// colours come back almost exactly).
constexpr unsigned char kRedBlueJpeg[] = {
    0xff, 0xd8, 0xff, 0xe0, 0x00, 0x10, 0x4a, 0x46, 0x49, 0x46, 0x00, 0x01, 0x01, 0x00, 0x00, 0x01, 0x00, 0x01,
    0x00, 0x00, 0xff, 0xdb, 0x00, 0x43, 0x00, 0x03, 0x02, 0x02, 0x03, 0x02, 0x02, 0x03, 0x03, 0x03, 0x03, 0x04,
    0x03, 0x03, 0x04, 0x05, 0x08, 0x05, 0x05, 0x04, 0x04, 0x05, 0x0a, 0x07, 0x07, 0x06, 0x08, 0x0c, 0x0a, 0x0c,
    0x0c, 0x0b, 0x0a, 0x0b, 0x0b, 0x0d, 0x0e, 0x12, 0x10, 0x0d, 0x0e, 0x11, 0x0e, 0x0b, 0x0b, 0x10, 0x16, 0x10,
    0x11, 0x13, 0x14, 0x15, 0x15, 0x15, 0x0c, 0x0f, 0x17, 0x18, 0x16, 0x14, 0x18, 0x12, 0x14, 0x15, 0x14, 0xff,
    0xdb, 0x00, 0x43, 0x01, 0x03, 0x04, 0x04, 0x05, 0x04, 0x05, 0x09, 0x05, 0x05, 0x09, 0x14, 0x0d, 0x0b, 0x0d,
    0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14,
    0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14,
    0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0xff, 0xc0, 0x00, 0x11,
    0x08, 0x00, 0x08, 0x00, 0x10, 0x03, 0x01, 0x11, 0x00, 0x02, 0x11, 0x01, 0x03, 0x11, 0x01, 0xff, 0xc4, 0x00,
    0x15, 0x00, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x07, 0x08, 0xff, 0xc4, 0x00, 0x14, 0x10, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff, 0xc4, 0x00, 0x15, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x09, 0x07, 0xff, 0xc4, 0x00, 0x14, 0x11, 0x01, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff, 0xda, 0x00,
    0x0c, 0x03, 0x01, 0x00, 0x02, 0x11, 0x03, 0x11, 0x00, 0x3f, 0x00, 0x9d, 0x10, 0xc2, 0xa6, 0x02, 0x38, 0xc1,
    0xd1, 0xff, 0xd9};

std::string jpeg() { return std::string(reinterpret_cast<const char*>(kRedBlueJpeg), sizeof kRedBlueJpeg); }

// An EXIF segment (APP1) that says nothing but the orientation, in the byte
// order asked for.
std::string exifSegment(int orientation, bool bigEndian) {
  const auto u16 = [&](unsigned v) {
    const char high = char(v >> 8), low = char(v & 0xff);
    return bigEndian ? std::string{high, low} : std::string{low, high};
  };
  const auto u32 = [&](unsigned v) { return bigEndian ? u16(v >> 16) + u16(v & 0xffff) : u16(v & 0xffff) + u16(v >> 16); };
  std::string tiff = (bigEndian ? "MM" : "II") + u16(42) + u32(8);  // the directory follows the header
  tiff += u16(2);                                                   // two entries
  tiff += u16(0x010F) + u16(2) + u32(4) + std::string("af\0\0", 4);       // Make: text, in place
  tiff += u16(0x0112) + u16(3) + u32(1) + u16(unsigned(orientation)) + u16(0);
  tiff += u32(0);                                                   // no further directory
  const std::string content = std::string("Exif\0\0", 6) + tiff;
  const unsigned length = unsigned(content.size()) + 2;
  return std::string("\xFF\xE1") + char(length >> 8) + char(length & 0xff) + content;
}

// The JPEG above as a camera held that way would have written it.
std::string jpegWithOrientation(int orientation, bool bigEndian = true) {
  std::string file = jpeg();
  file.insert(2, exifSegment(orientation, bigEndian));  // straight after the start marker
  return file;
}

// Pixel (x, y) as 0xRRGGBBAA.
unsigned pixel(const af::Image& image, int x, int y) {
  const unsigned char* p = &image.rgba[4 * (std::size_t(y) * std::size_t(image.width) + std::size_t(x))];
  return unsigned(p[0]) << 24 | unsigned(p[1]) << 16 | unsigned(p[2]) << 8 | p[3];
}

bool isRed(const af::Image& image, int x, int y) {
  const unsigned p = pixel(image, x, y);
  return (p >> 24) > 240 && ((p >> 16) & 0xff) < 15 && ((p >> 8) & 0xff) < 15 && (p & 0xff) == 255;
}
bool isBlue(const af::Image& image, int x, int y) {
  const unsigned p = pixel(image, x, y);
  return (p >> 24) < 15 && ((p >> 16) & 0xff) < 15 && ((p >> 8) & 0xff) > 240 && (p & 0xff) == 255;
}

// A 2 x 3 picture with a number in the red channel of each pixel:
//   1 2
//   3 4
//   5 6
af::Image numbered() {
  af::Image image;
  image.width = 2;
  image.height = 3;
  for (unsigned char i = 1; i <= 6; ++i) image.rgba.insert(image.rgba.end(), {i, 0, 0, 255});
  return image;
}
std::string numbers(const af::Image& image) {
  std::string out = std::to_string(image.width) + "x" + std::to_string(image.height) + ":";
  for (std::size_t i = 0; i < image.rgba.size(); i += 4) out += char('0' + image.rgba[i]);
  return out;
}

}  // namespace

TEST_CASE("a PNG comes back as it was encoded") {
  af::Image image;
  image.width = 3;
  image.height = 2;
  image.rgba = {255, 0, 0, 255, 0, 255, 0, 128, 0, 0, 255, 0, 1, 2, 3, 4, 250, 251, 252, 253, 9, 8, 7, 255};
  const std::string png = af::encodePng(image);
  REQUIRE(png.size() > 8);
  CHECK(png.substr(1, 3) == "PNG");
  const af::Image back = af::decodeImage(png);
  CHECK(back.width == 3);
  CHECK(back.height == 2);
  CHECK(back.rgba == image.rgba);
  CHECK(pixel(back, 1, 0) == 0x00FF0080u);  // rows from the top, pixels from the left
  CHECK(pixel(back, 0, 1) == 0x01020304u);
}

TEST_CASE("what is no image, and pixels that do not match the size, are errors") {
  CHECK_THROWS_AS(af::decodeImage(""), af::Error);
  CHECK_THROWS_AS(af::decodeImage("this is not a picture, whatever its name says"), af::Error);
  const std::string png = af::encodePng(numbered());
  CHECK_THROWS_AS(af::decodeImage(png.substr(0, png.size() / 2)), af::Error);

  af::Image image = numbered();
  image.rgba.pop_back();
  CHECK_THROWS_AS(af::encodePng(image), af::Error);
  CHECK_THROWS_AS(af::encodePng(af::Image{}), af::Error);
}

TEST_CASE("a BMP is decoded too, bottom row last") {
  // 2 x 2 pixels of 24 bits, rows stored from the bottom, padded to 4 bytes: blue green / red white.
  const unsigned char bmp[] = {
      'B', 'M', 70, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0,                          // file header: size, offset of the pixels
      40, 0, 0, 0, 2, 0, 0, 0, 2, 0, 0, 0, 1, 0, 24, 0, 0, 0, 0, 0, 16, 0, 0, 0,  // info header: 2 x 2, 24 bits
      0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
      0, 0, 255, 255, 255, 255, 0, 0,   // bottom row: red, white (stored as BGR)
      255, 0, 0, 0, 255, 0, 0, 0};      // top row: blue, green
  const af::Image image = af::decodeImage(std::string(reinterpret_cast<const char*>(bmp), sizeof bmp));
  REQUIRE(image.width == 2);
  REQUIRE(image.height == 2);
  CHECK(pixel(image, 0, 0) == 0x0000FFFFu);
  CHECK(pixel(image, 1, 0) == 0x00FF00FFu);
  CHECK(pixel(image, 0, 1) == 0xFF0000FFu);
  CHECK(pixel(image, 1, 1) == 0xFFFFFFFFu);
}

TEST_CASE("the EXIF orientation is found in either byte order, and only where there is one") {
  CHECK(af::exifOrientation(jpeg()) == 1);
  for (int orientation = 1; orientation <= 8; ++orientation) {
    CAPTURE(orientation);
    CHECK(af::exifOrientation(jpegWithOrientation(orientation, true)) == orientation);
    CHECK(af::exifOrientation(jpegWithOrientation(orientation, false)) == orientation);
  }
  // Values that mean nothing, and files that are cut short or no JPEG at all.
  CHECK(af::exifOrientation(jpegWithOrientation(0)) == 1);
  CHECK(af::exifOrientation(jpegWithOrientation(9)) == 1);
  const std::string file = jpegWithOrientation(6);
  for (std::size_t size = 0; size < 60; ++size) {
    CAPTURE(size);
    const int found = af::exifOrientation(file.substr(0, size));
    CHECK((found == 1 || found == 6));
  }
  CHECK(af::exifOrientation(file.substr(0, 20)) == 1);
  CHECK(af::exifOrientation(af::encodePng(numbered())) == 1);
  CHECK(af::exifOrientation("") == 1);
  // An EXIF block after the picture data is not the picture's.
  CHECK(af::exifOrientation(jpeg() + exifSegment(6, true)) == 1);
}

TEST_CASE("each orientation is put upright") {
  const af::Image stored = numbered();
  CHECK(numbers(af::oriented(stored, 1)) == "2x3:123456");
  CHECK(numbers(af::oriented(stored, 2)) == "2x3:214365");  // mirrored
  CHECK(numbers(af::oriented(stored, 3)) == "2x3:654321");  // turned by half
  CHECK(numbers(af::oriented(stored, 4)) == "2x3:563412");  // flipped
  CHECK(numbers(af::oriented(stored, 5)) == "3x2:135246");  // transposed
  CHECK(numbers(af::oriented(stored, 6)) == "3x2:531642");  // a quarter clockwise: the left column is on top
  CHECK(numbers(af::oriented(stored, 7)) == "3x2:642531");
  CHECK(numbers(af::oriented(stored, 8)) == "3x2:246135");  // a quarter anticlockwise: the right column is on top
  CHECK(numbers(af::oriented(stored, 0)) == "2x3:123456");  // no such orientation: as it is
  CHECK(numbers(af::oriented(stored, 9)) == "2x3:123456");
}

TEST_CASE("a JPEG from a camera held on its side comes out upright") {
  const af::Image plain = af::decodeImage(jpeg());
  REQUIRE(plain.width == 16);
  REQUIRE(plain.height == 8);
  CHECK(isRed(plain, 2, 4));
  CHECK(isBlue(plain, 13, 4));

  const af::Image clockwise = af::decodeImage(jpegWithOrientation(6));
  REQUIRE(clockwise.width == 8);
  REQUIRE(clockwise.height == 16);
  CHECK(isRed(clockwise, 4, 2));
  CHECK(isBlue(clockwise, 4, 13));

  const af::Image anticlockwise = af::decodeImage(jpegWithOrientation(8, false));
  REQUIRE(anticlockwise.width == 8);
  REQUIRE(anticlockwise.height == 16);
  CHECK(isBlue(anticlockwise, 4, 2));
  CHECK(isRed(anticlockwise, 4, 13));

  const af::Image upsideDown = af::decodeImage(jpegWithOrientation(3));
  REQUIRE(upsideDown.width == 16);
  CHECK(isBlue(upsideDown, 2, 4));
  CHECK(isRed(upsideDown, 13, 4));
}
