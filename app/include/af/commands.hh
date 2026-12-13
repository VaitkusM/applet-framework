// Commands: the scripting interface of an applet.
//
// A command is a named function taking JSON arguments plus optional binary
// arrays and returning the same.  Everything that drives an applet from the
// outside — JavaScript on the page, Python in the browser (Pyodide), or a
// Python / Julia process over the WebSocket bridge — goes through this one
// registry, so a command registered here is immediately available in every
// language:
//
//   af::commands().add("patch.setDegree", R"(Set the degree of a side.
//   Arguments:
//     side: integer - the side, counted from 0
//     degree: integer, 1 to 9
//   Example: {"side": 0, "degree": 3})",
//       [this](const af::Json& args, const af::Arrays&) {
//         setDegree(args.at("side"), args.at("degree"));
//         return af::Reply{};
//       });
//
// The description is what a user of the command reads (the "help" command,
// help() in Python and Julia), so it says how to call it, in this layout:
//
//   What the command does, in a sentence or two.
//   Arguments:                    (leave the section out if there are none;
//     name: type - meaning         "Arguments (all optional):" and the like
//     a, b: type - meaning         are fine as headings)
//   Arrays:                       the arrays it takes
//     points: N x 3 numbers - ...
//   Returns:                      the keys of the result, as a list like the
//     key: type - meaning         arguments, or a sentence on the same line
//   Returns arrays:               the arrays it gives back
//     values: N numbers - ...
//   Example: {"name": "m"} + points, triangles
//
// The types are those of JSON, in plain words: string, number, integer, true
// or false, [x, y, z], a list.  "Example:" is followed by the arguments of a
// typical call as JSON and, after " + ", the names of the arrays sent along;
// the clients show it as a call in their own language.  Every argument and
// array of the example must be one that the sections name (the tests of the
// Python client check that for the applet they run).  Paragraphs of plain
// text may stand anywhere.
//
// See docs/scripting.md for the built-in commands and the wire format.
#pragma once

#include <af/geom/types.hh>

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace af {

using Json = nlohmann::json;

// A set of named numeric arrays travelling with a command or a reply.
// On the wire they are described in JSON (`name`, `dtype`, `shape`) and their
// bytes are concatenated, little-endian, each padded to a multiple of 8.
class Arrays {
public:
  Arrays() = default;
  // Parse the arrays described by `descriptors` out of `payload`.
  // Throws af::Error if the description and the payload disagree.
  Arrays(const Json& descriptors, std::span<const std::byte> payload);

  bool has(std::string_view name) const { return entries_.find(name) != entries_.end(); }
  // The array converted to element type T (any numeric dtype is accepted).
  // Throws af::Error if it is missing.
  template <class T>
  std::vector<T> get(std::string_view name) const;
  // Convenience: an N x 3 array as points.  Throws af::Error for another shape.
  std::vector<Vec3> points(std::string_view name) const;
  // Throws af::Error unless the array has shape N x `columns`.
  void requireColumns(std::string_view name, std::size_t columns) const;
  // The shape of an array, e.g. {N, 3}.
  std::vector<std::size_t> shape(std::string_view name) const;

  // Add an array.  `shape` defaults to one dimension.
  template <class T>
  void add(std::string name, std::span<const T> values, std::vector<std::size_t> shape = {});
  void addPoints(std::string name, std::span<const Vec3> points);

  // Wire form: descriptors as JSON, and the concatenated bytes.
  Json descriptors() const;
  std::vector<std::byte> payload() const;

private:
  struct Entry {
    std::string dtype;  // "f8", "f4", "i4", "u4", "i8", "u8", "u1", ...
    std::vector<std::size_t> shape;
    std::vector<std::byte> bytes;
  };
  const Entry& entry(std::string_view name) const;
  static void convert(const Entry& entry, std::string_view toDtype, void* out);
  template <class T> static const char* dtypeOf();

  std::map<std::string, Entry, std::less<>> entries_;
};

// What a command returns.
struct Reply {
  Json result = nullptr;
  Arrays arrays;
};

using Command = std::function<Reply(const Json& args, const Arrays& arrays)>;

class CommandRegistry {
public:
  // Register (or replace) a command.  `help` is its description for users, in
  // the layout given at the top of this file; the built-in "help" command
  // returns it.
  void add(std::string name, std::string help, Command command);
  bool has(std::string_view name) const { return commands_.find(name) != commands_.end(); }
  // Run a command.  Throws af::Error for an unknown name; exceptions thrown by
  // the command itself propagate.
  Reply call(std::string_view name, const Json& args = Json::object(), const Arrays& arrays = {}) const;
  // (name, help) of every command, sorted by name.
  std::vector<std::pair<std::string, std::string>> list() const;

  // Run a command given in wire form and return the reply in wire form; never
  // throws.  Request header: {"cmd": name, "args": {...}, "arrays": [...]}.
  // Reply header: {"ok": true, "result": ..., "arrays": [...]} or
  // {"ok": false, "error": "..."}.
  struct Wire {
    std::string header;
    std::vector<std::byte> payload;
  };
  Wire callWire(std::string_view header, std::span<const std::byte> payload) const;

private:
  struct Entry {
    std::string help;
    Command command;
  };
  std::map<std::string, Entry, std::less<>> commands_;
};

// The applet's command registry.
CommandRegistry& commands();

// --- implementation of the templates --------------------------------------------

template <class T>
const char* Arrays::dtypeOf() {
  static_assert(std::is_arithmetic_v<T>, "arrays hold numbers");
  if (std::is_floating_point_v<T>) return sizeof(T) == 8 ? "f8" : "f4";
  constexpr const char* kSigned[] = {"i1", "i2", "i4", "i8"};
  constexpr const char* kUnsigned[] = {"u1", "u2", "u4", "u8"};
  const int log2 = sizeof(T) == 1 ? 0 : sizeof(T) == 2 ? 1 : sizeof(T) == 4 ? 2 : 3;
  return std::is_signed_v<T> ? kSigned[log2] : kUnsigned[log2];
}

template <class T>
std::vector<T> Arrays::get(std::string_view name) const {
  const Entry& e = entry(name);
  // The element count follows from the bytes held, which were checked
  // against the shape when the array was created.
  std::vector<T> out(e.bytes.size() / (e.dtype[1] - '0'));
  convert(e, dtypeOf<T>(), out.data());
  return out;
}

template <class T>
void Arrays::add(std::string name, std::span<const T> values, std::vector<std::size_t> shape) {
  Entry e;
  e.dtype = dtypeOf<T>();
  e.shape = shape.empty() ? std::vector<std::size_t>{values.size()} : std::move(shape);
  const auto bytes = std::as_bytes(values);
  e.bytes.assign(bytes.begin(), bytes.end());
  entries_.insert_or_assign(std::move(name), std::move(e));
}

}  // namespace af
