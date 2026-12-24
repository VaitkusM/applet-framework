// The platform layer, as far as it can be tested without a window: data that
// outlives the session, and the frames of a video.
#include <af/platform.hh>
#include <af/recent.hh>

#include <doctest.h>

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace platform = af::platform;

TEST_CASE("remembered data comes back, byte for byte, until it is forgotten") {
  // On the desktop the data goes below the configuration directory: a
  // temporary one here.  (Under node, where the browser build of the tests
  // runs, there is no storage: nothing is kept, and nothing fails.)
  const std::filesystem::path directory = std::filesystem::temp_directory_path() / "af-test-config";
  std::filesystem::remove_all(directory);
  setenv("XDG_CONFIG_HOME", directory.string().c_str(), 1);

  std::string bytes;
  for (int i = 0; i < 256; ++i) bytes.push_back(char(i));
  const bool kept = platform::remember("test.key_1", bytes);
  if (!platform::hasFileDialog()) REQUIRE(kept);  // the desktop keeps it
  if (kept) {
    CHECK(platform::recall("test.key_1") == bytes);
    CHECK(platform::remember("test.key_1", "other"));
    CHECK(platform::recall("test.key_1") == std::string("other"));
    CHECK(platform::remember("empty", ""));
    CHECK(platform::recall("empty") == std::string());
    platform::forget("test.key_1");
  }
  CHECK_FALSE(platform::recall("test.key_1").has_value());
  CHECK_FALSE(platform::recall("never-kept").has_value());
  platform::forget("never-kept");  // nothing to do, nothing thrown

  // Keys are plain names: nothing that could leave the folder.
  for (const char* key : {"", ".", "..", "a/b", "../x", "a b", "k\\x", "name?"}) {
    CAPTURE(key);
    CHECK_FALSE(platform::remember(key, "x"));
    CHECK_FALSE(platform::recall(key).has_value());
    platform::forget(key);
  }
  CHECK_FALSE(platform::remember(std::string(65, 'k'), "x"));
  std::filesystem::remove_all(directory);
}

TEST_CASE("recent files: most recent first, once each, twenty at most, kept between sessions") {
  const std::filesystem::path directory = std::filesystem::temp_directory_path() / "af-test-config";
  std::filesystem::remove_all(directory);
  setenv("XDG_CONFIG_HOME", directory.string().c_str(), 1);
  const bool storage = platform::remember("probe", "x");  // (none under node)
  platform::forget("probe");

  af::RecentFiles recent;
  recent.restore();
  CHECK(recent.entries().empty());
  recent.add({"a.obj", "contents of a"}, false);
  recent.add({"sample.obj", "ignored"}, true);
  recent.add({"b.obj", std::string("\0\n\xff", 3)}, false);
  REQUIRE(recent.entries().size() == 3);
  CHECK(recent.entries()[0].name == "b.obj");
  CHECK(recent.entries()[1].sample);
  CHECK(recent.entries()[1].data.empty());  // the applet has it
  // Again: to the top, not twice.  A file and a sample of one name are two things.
  recent.add({"a.obj", "new contents of a"}, false);
  recent.add({"a.obj", ""}, true);
  REQUIRE(recent.entries().size() == 4);
  CHECK(recent.entries()[0].sample);
  CHECK(recent.entries()[1].data == "new contents of a");

  // A file too large for the storage is listed for the session only.
  recent.add({"large.obj", std::string(af::RecentFiles::kMaxStoredFile + 1, 'x')}, false);
  CHECK(recent.entries()[0].name == "large.obj");

  af::RecentFiles next;  // another session
  next.restore();
  if (storage) {
    REQUIRE(next.entries().size() == 4);
    CHECK(next.entries()[0].name == "a.obj");
    CHECK(next.entries()[0].sample);
    CHECK(next.entries()[1].data == "new contents of a");
    CHECK(next.entries()[2].data == std::string("\0\n\xff", 3));
    CHECK(next.entries()[3].name == "sample.obj");
  } else {
    CHECK(next.entries().empty());
  }

  // One entry off the list: gone from the storage too, the others in order.
  recent.remove(2);  // "a.obj", the file
  recent.remove(99);  // no such entry: nothing happens
  REQUIRE(recent.entries().size() == 4);
  CHECK(recent.entries()[0].name == "large.obj");
  CHECK(recent.entries()[1].sample);
  CHECK(recent.entries()[2].name == "b.obj");
  next.restore();
  if (storage) {
    REQUIRE(next.entries().size() == 3);
    CHECK(next.entries()[0].sample);
    CHECK(next.entries()[1].data == std::string("\0\n\xff", 3));
    CHECK(next.entries()[2].name == "sample.obj");
  }

  CHECK(af::RecentFiles::kMaxEntries == 20);
  for (int i = 0; i < 26; ++i) recent.add({"f" + std::to_string(i) + ".obj", "contents " + std::to_string(i)}, false);
  REQUIRE(recent.entries().size() == af::RecentFiles::kMaxEntries);
  CHECK(recent.entries().front().name == "f25.obj");
  CHECK(recent.entries().back().name == "f6.obj");
  next.restore();
  if (storage) {
    // (Slots of two digits among them.)
    REQUIRE(next.entries().size() == af::RecentFiles::kMaxEntries);
    for (std::size_t i = 0; i < next.entries().size(); ++i) {
      CHECK(next.entries()[i].name == "f" + std::to_string(25 - i) + ".obj");
      CHECK(next.entries()[i].data == "contents " + std::to_string(25 - i));
    }
    // A list written with one digit per slot (eight entries at most, before) is read as it was.
    platform::remember("recent", "F 0 old.obj\nS sample.obj\nF 7 other.obj\n");
    platform::remember("recent.7", "the other one");
    next.restore();
    REQUIRE(next.entries().size() == 3);
    CHECK(next.entries()[0].data == "contents 25");  // slot 0 as stored above
    CHECK(next.entries()[2].name == "other.obj");
    CHECK(next.entries()[2].data == "the other one");
    recent.add({"again.obj", "x"}, false);  // (writes the list of this session back)
  }

  recent.clear();
  CHECK(recent.entries().empty());
  next.restore();
  CHECK(next.entries().empty());
  if (storage) CHECK_FALSE(platform::recall("recent.0").has_value());
  std::filesystem::remove_all(directory);
}

namespace {

// Where the white square of tools/fixtures/clip.webm is in a frame: the mean
// column of the bright pixels, and how many there are.
struct Square {
  double x = 0;
  int pixels = 0;
};
Square findSquare(const af::Image& image) {
  Square square;
  for (int y = 0; y < image.height; ++y)
    for (int x = 0; x < image.width; ++x)
      if (image.rgba[4 * (std::size_t(y) * std::size_t(image.width) + std::size_t(x))] > 128) {
        square.x += x;
        ++square.pixels;
      }
  if (square.pixels) square.x /= square.pixels;
  return square;
}

// What a call of decodeVideo() led to.
struct Decoded {
  std::vector<af::VideoFrame> frames;
  int count = -1;        // as reported at the end
  double duration = -1;
  std::string error;
  bool ended = false;
};
Decoded decode(const af::File& video, const af::VideoRequest& request) {
  Decoded decoded;
  platform::decodeVideo(
      video, request, [&](af::VideoFrame frame) { decoded.frames.push_back(std::move(frame)); },
      [&](int count, double duration) {
        decoded.count = count;
        decoded.duration = duration;
        decoded.ended = true;
      },
      [&](std::string error) {
        decoded.error = std::move(error);
        decoded.ended = true;
      });
  CHECK(decoded.frames.empty());  // nothing happens inside the call
  CHECK_FALSE(decoded.ended);
  for (int step = 0; step < 1000 && !decoded.ended; ++step) platform::poll();
  return decoded;
}

}  // namespace

// tools/fixtures/clip.webm: one second of 64 x 48 pixels at ten frames a
// second, a white square of 16 pixels moving to the right over black, from
// column 4 at 40 pixels a second.  (How it was made: tools/fixtures/README.md.)
TEST_CASE("frames of a video: as many as asked for, in order, scaled down, from the times asked for") {
  // Where there is ffmpeg: on a desktop that has it installed.  (The browser's
  // decoder is tested in the browser: tools/test-web.mjs.)
  std::ifstream in(AF_TEST_FIXTURES "/clip.webm", std::ios::binary);
  if (!platform::hasVideoDecoder() || !in) {
    MESSAGE("skipped: no video decoder here");
    return;
  }
  std::ostringstream bytes;
  bytes << in.rdbuf();
  const af::File clip{"clip.webm", std::move(bytes).str()};

  af::VideoRequest request;
  request.frames = 5;
  Decoded decoded = decode(clip, request);
  CHECK(decoded.error == "");
  CHECK(decoded.count == 5);
  CHECK(decoded.duration == doctest::Approx(1.0).epsilon(0.05));
  REQUIRE(decoded.frames.size() == 5);
  double before = -1;
  for (int i = 0; i < 5; ++i) {
    const af::VideoFrame& frame = decoded.frames[std::size_t(i)];
    CAPTURE(i);
    CHECK(frame.index == i);
    CHECK(frame.time == doctest::Approx(0.1 + 0.2 * i));  // the middles of five parts of a second
    CHECK(frame.image.width == 64);                        // never scaled up
    CHECK(frame.image.height == 48);
    REQUIRE(frame.image.rgba.size() == 64u * 48u * 4u);
    CHECK(frame.image.rgba[3] == 255);
    const Square square = findSquare(frame.image);
    CHECK(square.pixels == doctest::Approx(256).epsilon(0.2));
    // The square where it is at that time, give or take the frame before or after.
    CHECK(std::abs(square.x - (4 + 7.5 + 40 * frame.time)) < 5.0);
    CHECK(square.x > before + 4);  // and so the frames differ, and come in order
    before = square.x;
  }

  // A part of the video, scaled down; the last frame is the one still on at the end.
  request.frames = 2;
  request.maxSize = 32;
  request.start = 0.5;
  request.end = 5.0;  // beyond the end: the end
  decoded = decode(clip, request);
  CHECK(decoded.error == "");
  REQUIRE(decoded.frames.size() == 2);
  CHECK(decoded.frames[0].time == doctest::Approx(0.625));
  CHECK(decoded.frames[1].time == doctest::Approx(0.875));
  CHECK(decoded.frames[0].image.width == 32);
  CHECK(decoded.frames[0].image.height == 24);
  CHECK(findSquare(decoded.frames[1].image).x > findSquare(decoded.frames[0].image).x + 2);
  request = {};
  request.frames = 1;
  request.start = 0.99;
  decoded = decode(clip, request);
  CHECK(decoded.count == 1);
  REQUIRE(decoded.frames.size() == 1);
  CHECK(findSquare(decoded.frames[0].image).x > 44);

  // No frames asked for: the length alone.
  request = {};
  request.frames = 0;
  decoded = decode(clip, request);
  CHECK(decoded.count == 0);
  CHECK(decoded.duration == doctest::Approx(1.0).epsilon(0.05));
  CHECK(decoded.frames.empty());

  // What is no video is reported, not thrown; and two requests are served in turn.
  Decoded bad, good;
  platform::decodeVideo({"notes.mp4", "this is no video"}, {}, [&](af::VideoFrame) { bad.frames.emplace_back(); },
                        [&](int, double) { bad.ended = true; }, [&](std::string error) { bad.error = std::move(error); });
  request.frames = 3;
  platform::decodeVideo(clip, request, [&](af::VideoFrame frame) { good.frames.push_back(std::move(frame)); },
                        [&](int count, double) { good.count = count; }, [&](std::string error) { good.error = std::move(error); });
  for (int step = 0; step < 1000 && good.count < 0 && good.error.empty(); ++step) platform::poll();
  CHECK(bad.error != "");
  CHECK_FALSE(bad.ended);
  CHECK(bad.frames.empty());
  CHECK(good.error == "");
  CHECK(good.count == 3);
  CHECK(good.frames.size() == 3);
}
