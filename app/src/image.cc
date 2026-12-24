#include <af/image.hh>

#include <stb_image.h>
#include <stb_image_write.h>

#include <climits>
#include <cstddef>
#include <cstring>

namespace af {
namespace {

// Bounds-checked reads of the integers of a TIFF structure, in either byte order.
struct Bytes {
  std::string_view data;
  bool bigEndian = true;

  bool has(std::size_t at, std::size_t count) const { return at <= data.size() && count <= data.size() - at; }
  unsigned byte(std::size_t at) const { return static_cast<unsigned char>(data[at]); }
  unsigned u16(std::size_t at) const {
    return bigEndian ? byte(at) << 8 | byte(at + 1) : byte(at + 1) << 8 | byte(at);
  }
  std::size_t u32(std::size_t at) const {
    return bigEndian ? std::size_t(u16(at)) << 16 | u16(at + 2) : std::size_t(u16(at + 2)) << 16 | u16(at);
  }
};

// The orientation in an EXIF block: a TIFF file in small, whose first
// directory may hold tag 0x0112, a 16-bit number.
int tiffOrientation(std::string_view tiff) {
  Bytes bytes{tiff};
  if (!bytes.has(0, 8)) return 1;
  if (tiff.substr(0, 2) == "II") bytes.bigEndian = false;
  else if (tiff.substr(0, 2) != "MM") return 1;
  if (bytes.u16(2) != 42) return 1;
  const std::size_t directory = bytes.u32(4);
  if (!bytes.has(directory, 2)) return 1;
  const std::size_t count = bytes.u16(directory);
  for (std::size_t i = 0; i < count; ++i) {
    const std::size_t entry = directory + 2 + 12 * i;  // tag, type, count, value: 2 + 2 + 4 + 4 bytes
    if (!bytes.has(entry, 12)) return 1;
    if (bytes.u16(entry) != 0x0112) continue;
    const unsigned value = bytes.u16(entry + 8);
    const bool isShort = bytes.u16(entry + 2) == 3 && bytes.u32(entry + 4) == 1;
    return isShort && value >= 1 && value <= 8 ? int(value) : 1;
  }
  return 1;
}

}  // namespace

int exifOrientation(std::string_view jpeg) {
  const Bytes bytes{jpeg};
  if (!bytes.has(0, 2) || bytes.u16(0) != 0xFFD8) return 1;
  // The segments before the picture data: a marker (0xFF, a code), then,
  // for all that matter here, a length that counts itself and the content.
  for (std::size_t at = 2; bytes.has(at, 4);) {
    if (bytes.byte(at) != 0xFF) return 1;
    const unsigned code = bytes.byte(at + 1);
    if (code == 0xFF) {  // a fill byte before the marker
      ++at;
      continue;
    }
    if (code == 0xDA || code == 0xD9) return 1;  // the scan, the end: no EXIF before the pixels
    if (code == 0x01 || (code >= 0xD0 && code <= 0xD8)) {  // markers that stand alone
      at += 2;
      continue;
    }
    const std::size_t length = bytes.u16(at + 2);
    if (length < 2 || !bytes.has(at + 2, length)) return 1;
    const std::string_view content = jpeg.substr(at + 4, length - 2);
    if (code == 0xE1 && content.substr(0, 6) == std::string_view("Exif\0\0", 6)) return tiffOrientation(content.substr(6));
    at += 2 + length;
  }
  return 1;
}

Image oriented(const Image& stored, int orientation) {
  if (orientation < 2 || orientation > 8) return stored;
  const int w = stored.width, h = stored.height;
  const bool onItsSide = orientation >= 5;
  Image image;
  image.width = onItsSide ? h : w;
  image.height = onItsSide ? w : h;
  image.rgba.resize(stored.rgba.size());
  for (int y = 0; y < image.height; ++y)
    for (int x = 0; x < image.width; ++x) {
      // Where pixel (x, y) of the upright picture is in the stored one.
      int sx = x, sy = y;
      switch (orientation) {
        case 2: sx = w - 1 - x; break;                  // mirrored
        case 3: sx = w - 1 - x; sy = h - 1 - y; break;  // upside down
        case 4: sy = h - 1 - y; break;                  // flipped
        case 5: sx = y; sy = x; break;                  // mirrored, then on its side
        case 6: sx = y; sy = h - 1 - x; break;          // to be turned a quarter clockwise
        case 7: sx = w - 1 - y; sy = h - 1 - x; break;
        case 8: sx = w - 1 - y; sy = x; break;          // to be turned a quarter anticlockwise
      }
      std::memcpy(&image.rgba[4 * (std::size_t(y) * std::size_t(image.width) + std::size_t(x))],
                  &stored.rgba[4 * (std::size_t(sy) * std::size_t(w) + std::size_t(sx))], 4);
    }
  return image;
}

Image decodeImage(std::string_view encoded) {
  if (encoded.size() > std::size_t(INT_MAX)) throw Error("cannot decode image: too large");
  int width = 0, height = 0, channels = 0;
  unsigned char* pixels = stbi_load_from_memory(reinterpret_cast<const unsigned char*>(encoded.data()),
                                                int(encoded.size()), &width, &height, &channels, 4);
  if (!pixels) throw Error(std::string("cannot decode image: ") + stbi_failure_reason());
  Image image;
  image.width = width;
  image.height = height;
  image.rgba.assign(pixels, pixels + std::size_t(width) * std::size_t(height) * 4);
  stbi_image_free(pixels);
  // (1 for everything that is no JPEG.)
  const int orientation = exifOrientation(encoded);
  return orientation == 1 ? image : oriented(image, orientation);
}

std::string encodePng(const Image& image) {
  if (image.width <= 0 || image.height <= 0 ||
      image.rgba.size() != std::size_t(image.width) * std::size_t(image.height) * 4)
    throw Error("cannot encode image: the pixels do not match its size");
  std::string png;
  const auto append = [](void* context, void* data, int size) {
    static_cast<std::string*>(context)->append(static_cast<const char*>(data), std::size_t(size));
  };
  if (!stbi_write_png_to_func(append, &png, image.width, image.height, 4, image.rgba.data(), image.width * 4))
    throw Error("cannot encode image");
  return png;
}

}  // namespace af
