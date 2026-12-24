// Shared between the platform implementations: bookkeeping of pending
// asynchronous requests.
#pragma once

#include <af/platform.hh>

#include <algorithm>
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
  // `more`: further files follow for the same request (openFiles), which
  // therefore stays.
  void resolve(int token, File file, bool more = false) {
    if (token == 0) {
      if (drop) drop(std::move(file));
    } else if (more) {
      // (A copy: the handler may start requests of its own, and the map move.)
      if (const auto request = pending.find(token); request != pending.end())
        if (const auto done = request->second.done) done(std::move(file));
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

// A request for frames of a video (decodeVideo), with what was asked for put
// within bounds.
struct VideoJob {
  VideoRequest request;
  std::function<void(VideoFrame)> frame;
  std::function<void(int, double)> done;
  std::function<void(std::string)> failed;

  VideoJob(const VideoRequest& asked, std::function<void(VideoFrame)> frame, std::function<void(int, double)> done,
           std::function<void(std::string)> failed)
      : request(asked), frame(std::move(frame)), done(std::move(done)), failed(std::move(failed)) {
    request.frames = std::max(request.frames, 0);
    request.maxSize = std::max(request.maxSize, 1);
    if (!(request.start >= 0)) request.start = 0;  // (also what is no number)
    if (!(request.end >= 0)) request.end = -1;
  }
};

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
