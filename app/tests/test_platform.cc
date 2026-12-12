// The platform layer, as far as it can be tested without a window: data that
// outlives the session.
#include <af/platform.hh>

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
