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

// Remembered data lives in localStorage, under a name of its own for every
// page (applets of one site share the storage), as base64 text — the storage
// holds strings.  Every access is guarded: a browser may refuse it (blocked
// third-party storage in a frame, private modes) or be out of room.
EM_JS(int, af_js_remember, (const char* key, const char* data, int size), {
  try {
    const bytes = HEAPU8.subarray(data, data + size);
    let binary = "";
    for (let i = 0; i < bytes.length; i += 0x8000)
      binary += String.fromCharCode.apply(null, bytes.subarray(i, i + 0x8000));
    localStorage.setItem("af:" + location.pathname + ":" + UTF8ToString(key), btoa(binary));
    return 1;
  } catch (error) {
    return 0;
  }
});

// Returns a malloc'ed copy of the data and writes its size (little-endian,
// four bytes) to `size`; null if there is none.
EM_JS(char*, af_js_recall, (const char* key, unsigned char* size), {
  try {
    const item = localStorage.getItem("af:" + location.pathname + ":" + UTF8ToString(key));
    if (item === null) return 0;
    const binary = atob(item);
    const data = _malloc(Math.max(binary.length, 1));
    for (let i = 0; i < binary.length; ++i) HEAPU8[data + i] = binary.charCodeAt(i);
    for (let i = 0; i < 4; ++i) HEAPU8[size + i] = (binary.length >>> (8 * i)) & 0xff;
    return data;
  } catch (error) {
    return 0;
  }
});

EM_JS(void, af_js_forget, (const char* key), {
  try {
    localStorage.removeItem("af:" + location.pathname + ":" + UTF8ToString(key));
  } catch (error) {
  }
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

bool remember(std::string_view key, std::string_view data) {
  if (!detail::validKey(key)) return false;
  return af_js_remember(std::string(key).c_str(), data.data(), int(data.size())) != 0;
}

std::optional<std::string> recall(std::string_view key) {
  if (!detail::validKey(key)) return std::nullopt;
  unsigned char size[4] = {};
  char* data = af_js_recall(std::string(key).c_str(), size);
  if (!data) return std::nullopt;
  const std::size_t count = std::size_t(size[0]) | std::size_t(size[1]) << 8 | std::size_t(size[2]) << 16 |
                            std::size_t(size[3]) << 24;
  std::string out(data, count);
  std::free(data);
  return out;
}

void forget(std::string_view key) {
  if (detail::validKey(key)) af_js_forget(std::string(key).c_str());
}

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
