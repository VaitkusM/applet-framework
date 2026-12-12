// Shared between the platform implementations: bookkeeping of pending
// asynchronous requests.
#pragma once

#include <af/platform.hh>

#include <unordered_map>

namespace af::platform::detail {

struct Request {
  std::function<void(File)> done;
  std::function<void(std::string)> failed;
};

struct State {
  std::unordered_map<int, Request> pending;  // by token; token 0 is reserved for drops
  int nextToken = 1;
  std::function<void(File)> drop;
  std::function<void()> activity;

  int add(Request request) {
    pending.emplace(nextToken, std::move(request));
    return nextToken++;
  }
  // Deliver the result of request `token` (or a dropped file for token 0).
  void resolve(int token, File file) {
    if (token == 0) {
      if (drop) drop(std::move(file));
    } else if (auto node = pending.extract(token)) {
      if (node.mapped().done) node.mapped().done(std::move(file));
    }
    if (activity) activity();
  }
  void reject(int token, std::string error) {
    if (auto node = pending.extract(token))
      if (node.mapped().failed) node.mapped().failed(std::move(error));
    if (activity) activity();
  }
};

inline State& state() {
  static State s;
  return s;
}

// Whether `key` can name remembered data (see remember() in af/platform.hh).
inline bool validKey(std::string_view key) {
  const std::string_view allowed = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-";
  return !key.empty() && key.size() <= 64 && key.find_first_not_of(allowed) == std::string_view::npos &&
         key != "." && key != "..";
}

// The part of a path or URL after the last '/' (and before any '?' or '#').
inline std::string baseName(std::string_view location) {
  location = location.substr(0, location.find_first_of("?#"));
  const auto slash = location.find_last_of("/\\");
  return std::string(slash == std::string_view::npos ? location : location.substr(slash + 1));
}

}  // namespace af::platform::detail
