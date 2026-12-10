// Browser implementation of af/platform.hh.  The JavaScript halves live here
// too (EM_JS), so that the whole platform layer is in one file.
#include "platform_common.hh"

#include <emscripten.h>

#include <cstdlib>

namespace af::platform {
namespace {

// Take ownership of a malloc'ed C string returned from JavaScript.
std::string takeString(char* s) {
  std::string out = s ? s : "";
  std::free(s);
  return out;
}

}  // namespace

extern "C" {

// Called from JavaScript when an asynchronous request has produced a file.
// `data` is malloc'ed by the caller and freed here.
EMSCRIPTEN_KEEPALIVE void af_file_ready(int token, const char* name, char* data, int size) {
  File file{name, std::string(data, std::size_t(size))};
  std::free(data);
  detail::state().resolve(token, std::move(file));
}

EMSCRIPTEN_KEEPALIVE void af_file_failed(int token, const char* error) {
  detail::state().reject(token, error);
}

}  // extern "C"

// Copy an ArrayBuffer into the wasm heap and report it as file `name`.
EM_JS(void, af_js_install, (), {
  Module.afDeliver = (token, name, buffer) => {
    const bytes = new Uint8Array(buffer);
    const data = _malloc(Math.max(bytes.length, 1));
    HEAPU8.set(bytes, data);
    const namePtr = stringToNewUTF8(name);
    _af_file_ready(token, namePtr, data, bytes.length);
    _free(namePtr);
  };
  Module.afFail = (token, error) => {
    const errorPtr = stringToNewUTF8(String(error));
    _af_file_failed(token, errorPtr);
    _free(errorPtr);
  };
  // Files dropped anywhere on the page are delivered with token 0.
  addEventListener('dragover', (e) => e.preventDefault());
  addEventListener('drop', (e) => {
    e.preventDefault();
    for (const file of e.dataTransfer.files)
      file.arrayBuffer().then((buffer) => Module.afDeliver(0, file.name, buffer));
  });
});

EM_JS(char*, af_js_option, (const char* name), {
  const value = new URLSearchParams(location.search).get(UTF8ToString(name));
  return value === null ? 0 : stringToNewUTF8(value);
});

// All `file` parameters, joined by newlines (which cannot occur in a URL).
EM_JS(char*, af_js_startup_files, (), {
  return stringToNewUTF8(new URLSearchParams(location.search).getAll('file').join('\n'));
});

EM_JS(void, af_js_open_file, (int token, const char* accept), {
  const input = document.createElement('input');
  input.type = 'file';
  input.accept = UTF8ToString(accept);
  input.onchange = () => {
    const file = input.files[0];
    if (!file) return;
    file.arrayBuffer().then((buffer) => Module.afDeliver(token, file.name, buffer),
                            (error) => Module.afFail(token, error));
  };
  input.click();
});

EM_JS(void, af_js_save_file, (const char* name, const char* data, int size), {
  const blob = new Blob([HEAPU8.slice(data, data + size)], {type: 'application/octet-stream'});
  const link = document.createElement('a');
  link.href = URL.createObjectURL(blob);
  link.download = UTF8ToString(name);
  link.click();
  setTimeout(() => URL.revokeObjectURL(link.href), 1000);
});

EM_JS(void, af_js_fetch, (int token, const char* url, const char* name), {
  const fileName = UTF8ToString(name);
  fetch(UTF8ToString(url))
      .then((response) => {
        if (!response.ok) throw new Error('HTTP ' + response.status);
        return response.arrayBuffer();
      })
      .then((buffer) => Module.afDeliver(token, fileName, buffer),
            (error) => Module.afFail(token, error.message || error));
});

// Show a message over the page; af.js does the same for errors it catches.
EM_JS(void, af_js_fatal, (const char* message), {
  if (globalThis.afShowFatal) globalThis.afShowFatal(UTF8ToString(message));
  else console.error(UTF8ToString(message));
});

void init(int, char**) { af_js_install(); }

std::optional<std::string> option(std::string_view name) {
  char* value = af_js_option(std::string(name).c_str());
  if (!value) return std::nullopt;
  return takeString(value);
}

std::vector<std::string> startupFiles() {
  std::vector<std::string> files;
  const std::string all = takeString(af_js_startup_files());
  for (std::size_t begin = 0; begin < all.size();) {
    const std::size_t end = std::min(all.find('\n', begin), all.size());
    if (end > begin) files.push_back(all.substr(begin, end - begin));
    begin = end + 1;
  }
  return files;
}

bool hasFileDialog() { return true; }

void openFile(std::string_view accept, std::function<void(File)> done) {
  af_js_open_file(detail::state().add({std::move(done), {}}), std::string(accept).c_str());
}

bool saveFile(std::string_view name, std::string_view data) {
  af_js_save_file(std::string(name).c_str(), data.data(), int(data.size()));
  return true;
}

void fatal(std::string_view message) { af_js_fatal(std::string(message).c_str()); }

void fetch(std::string_view location, std::function<void(File)> done,
           std::function<void(std::string)> failed) {
  const int token = detail::state().add({std::move(done), std::move(failed)});
  af_js_fetch(token, std::string(location).c_str(), detail::baseName(location).c_str());
}

void onDrop(std::function<void(File)> handler) { detail::state().drop = std::move(handler); }
void onActivity(std::function<void()> handler) { detail::state().activity = std::move(handler); }

}  // namespace af::platform
