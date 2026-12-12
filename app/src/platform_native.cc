// Desktop implementation of af/platform.hh: options come from the command
// line and files from the file system.
#include "platform_common.hh"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

namespace af::platform {
namespace {

std::vector<std::string> arguments;
std::string program = "applet";  // the name the program was started under, without directories and extension

std::optional<std::string> readFile(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return std::nullopt;
  std::ostringstream data;
  data << in.rdbuf();
  return std::move(data).str();
}

// Where remembered data is kept: a folder of this program in the user's
// configuration directory.  Empty if the environment names none.
std::filesystem::path memoryDirectory() {
  std::filesystem::path base;
  if (const char* config = std::getenv("XDG_CONFIG_HOME"); config && *config) base = config;
  else if (const char* appData = std::getenv("APPDATA"); appData && *appData) base = appData;
  else if (const char* home = std::getenv("HOME"); home && *home) base = std::filesystem::path(home) / ".config";
  else return {};
  return base / "applet-framework" / program;
}

}  // namespace

void init(int argc, char** argv) {
  arguments.assign(argv + (argc > 0 ? 1 : 0), argv + argc);
  if (argc > 0 && argv[0]) {
    const std::string name = std::filesystem::path(argv[0]).stem().string();
    if (detail::validKey(name)) program = name;
  }
}

bool remember(std::string_view key, std::string_view data) {
  const std::filesystem::path directory = memoryDirectory();
  if (!detail::validKey(key) || directory.empty()) return false;
  std::error_code error;
  std::filesystem::create_directories(directory, error);
  if (error) return false;
  std::ofstream out(directory / std::string(key), std::ios::binary);
  out.write(data.data(), std::streamsize(data.size()));
  return bool(out);
}

std::optional<std::string> recall(std::string_view key) {
  const std::filesystem::path directory = memoryDirectory();
  if (!detail::validKey(key) || directory.empty()) return std::nullopt;
  return readFile((directory / std::string(key)).string());
}

void forget(std::string_view key) {
  const std::filesystem::path directory = memoryDirectory();
  if (!detail::validKey(key) || directory.empty()) return;
  std::error_code error;
  std::filesystem::remove(directory / std::string(key), error);
}

std::optional<std::string> option(std::string_view name) {
  const std::string flag = "--" + std::string(name);
  for (const std::string& a : arguments) {
    if (a == flag) return std::string();
    if (a.starts_with(flag + "=")) return a.substr(flag.size() + 1);
  }
  return std::nullopt;
}

std::vector<std::string> startupFiles() {
  std::vector<std::string> files;
  for (const std::string& a : arguments)
    if (!a.starts_with("--")) files.push_back(a);
  return files;
}

bool hasFileDialog() { return false; }

void openFile(std::string_view, std::function<void(File)>) {
  std::cerr << "No file dialog on the desktop build: drop a file onto the window, "
               "or pass it on the command line.\n";
}

bool saveFile(std::string_view name, std::string_view data) {
  std::ofstream out(std::string(name), std::ios::binary);
  out.write(data.data(), std::streamsize(data.size()));
  if (!out) std::cerr << "Cannot write " << name << "\n";
  return bool(out);
}

void fatal(std::string_view message) { std::cerr << message << "\n"; }

void fetch(std::string_view location, std::function<void(File)> done,
           std::function<void(std::string)> failed) {
  // Resolved immediately, but through the same path as the browser's
  // asynchronous replies so that callers see one behaviour.
  const int token = detail::state().add({std::move(done), std::move(failed)});
  if (auto data = readFile(std::string(location)))
    detail::state().resolve(token, {detail::baseName(location), std::move(*data)});
  else
    detail::state().reject(token, "cannot read " + std::string(location));
}

void onDrop(std::function<void(File)> handler) { detail::state().drop = std::move(handler); }
void onActivity(std::function<void()> handler) { detail::state().activity = std::move(handler); }

}  // namespace af::platform
