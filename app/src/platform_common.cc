// Parts of af/platform.hh that are the same on every platform.
#include "platform_common.hh"

#include <fstream>
#include <sstream>

namespace af::platform {

std::optional<File> readData(std::string_view dataDir, std::string_view path) {
  // Emscripten's in-memory file system makes std::ifstream work in the browser.
  std::ifstream in(std::string(dataDir) + "/" + std::string(path), std::ios::binary);
  if (!in) return std::nullopt;
  std::ostringstream data;
  data << in.rdbuf();
  return File{detail::baseName(path), std::move(data).str()};
}

}  // namespace af::platform
