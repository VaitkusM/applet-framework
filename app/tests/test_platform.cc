// The platform layer, as far as it can be tested without a window: data that
// outlives the session.
#include <af/platform.hh>
#include <af/recent.hh>

#include <doctest.h>

#include <cstdlib>
#include <filesystem>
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

TEST_CASE("recent files: most recent first, once each, eight at most, kept between sessions") {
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

  for (int i = 0; i < 12; ++i) recent.add({"f" + std::to_string(i) + ".obj", "x"}, false);
  REQUIRE(recent.entries().size() == af::RecentFiles::kMaxEntries);
  CHECK(recent.entries().front().name == "f11.obj");
  CHECK(recent.entries().back().name == "f4.obj");
  next.restore();
  if (storage) CHECK(next.entries().size() == af::RecentFiles::kMaxEntries);

  recent.clear();
  CHECK(recent.entries().empty());
  next.restore();
  CHECK(next.entries().empty());
  if (storage) CHECK_FALSE(platform::recall("recent.0").has_value());
  std::filesystem::remove_all(directory);
}
