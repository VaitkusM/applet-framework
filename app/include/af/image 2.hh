// Pictures in memory: decoding the common file formats, encoding PNG.
//
// For a picture on the screen hand the pixels to a Texture (af/gpu.hh):
//
//   af::Image image = af::decodeImage(file.data);        // throws af::Error
//   af::Texture texture(image.width, image.height, image.rgba.data());
#pragma once

#include <af/geom/types.hh>

#include <string>
#include <string_view>
#include <vector>

namespace af {

// An image in memory: 8 bits per channel, RGBA (alpha not premultiplied),
// rows from top to bottom, so pixel (x, y) starts at rgba[4 * (y * width + x)].
struct Image {
  int width = 0, height = 0;
  std::vector<unsigned char> rgba;  // width * height * 4 bytes
};

// Decode an image file held in memory: PNG, JPEG, BMP, GIF (the first frame)
// or TGA.  A JPEG that records how the camera was held (EXIF orientation, as
// phones write it) comes out upright.  Throws af::Error for anything else.
Image decodeImage(std::string_view encoded);

// Encode as a PNG file.  Throws af::Error if `image.rgba` does not hold
// width * height pixels.
std::string encodePng(const Image& image);

// The EXIF orientation recorded in a JPEG file: 1 to 8, and 1 — upright —
// for a file that records none (or is no JPEG).  2 to 4 are the picture
// mirrored, turned upside down, flipped; 5 to 8 lie on their side.
int exifOrientation(std::string_view jpeg);

// The picture as it is to be looked at, from the pixels as they were stored
// with EXIF orientation `orientation`.  (decodeImage() has done this.)
Image oriented(const Image& stored, int orientation);

}  // namespace af
