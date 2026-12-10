// Desktop implementation of af/platform.hh: options come from the command
// line and files from the file system.
#include "platform_common.hh"

#include <fstream>
#include <iostream>
#include <sstream>

namespace af::platform {
namespace {

std::vector<std::string> arguments;

std::optional<std::string> readFile(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return std::nullopt;
  std::ostringstream data;
  data << in.rdbuf();
  return std::move(data).str();
}

}  // namespace

void init(int argc, char** argv) { arguments.assign(argv + (argc > 0 ? 1 : 0), argv + argc); }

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
