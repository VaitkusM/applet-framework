#include <af/commands.hh>

#include <cstring>
#include <type_traits>

namespace af {
namespace {

// Size in bytes of one element of a dtype, or 0 if the dtype is unknown.
std::size_t itemSize(std::string_view dtype) {
  if (dtype.size() != 2 || std::string_view("fiu").find(dtype[0]) == std::string_view::npos) return 0;
  const std::size_t size = std::size_t(dtype[1] - '0');
  const bool valid = dtype[0] == 'f' ? (size == 4 || size == 8)
                                     : (size == 1 || size == 2 || size == 4 || size == 8);
  return valid ? size : 0;
}

// Product of the dimensions.  Throws af::Error if it exceeds `limit`, which
// also rules out overflow (descriptors come from scripts and other pages).
std::size_t elementCount(const std::vector<std::size_t>& shape, std::size_t limit) {
  std::size_t count = 1;
  for (std::size_t n : shape) {
    if (n != 0 && count > limit / n) throw Error("array is larger than its data");
    count *= n;
  }
  // (An array without dimensions holds one element, which must be there too.)
  if (count > limit) throw Error("array is larger than its data");
  return count;
}

constexpr std::size_t padded(std::size_t bytes) { return (bytes + 7) & ~std::size_t(7); }

// Call fn(T{}) with T the C++ type of `dtype`.
template <class Fn>
void withType(std::string_view dtype, Fn&& fn) {
  switch (dtype[0]) {
    case 'f': return dtype[1] == '8' ? fn(double{}) : fn(float{});
    case 'i':
      switch (dtype[1]) {
        case '1': return fn(std::int8_t{});
        case '2': return fn(std::int16_t{});
        case '4': return fn(std::int32_t{});
        default: return fn(std::int64_t{});
      }
    default:
      switch (dtype[1]) {
        case '1': return fn(std::uint8_t{});
        case '2': return fn(std::uint16_t{});
        case '4': return fn(std::uint32_t{});
        default: return fn(std::uint64_t{});
      }
  }
}

}  // namespace

// --- Arrays ---------------------------------------------------------------------

Arrays::Arrays(const Json& descriptors, std::span<const std::byte> payload) {
  if (descriptors.is_null()) return;
  std::size_t offset = 0;
  for (const Json& d : descriptors) {
    Entry e;
    e.dtype = d.at("dtype").get<std::string>();
    e.shape = d.at("shape").get<std::vector<std::size_t>>();
    const std::size_t item = itemSize(e.dtype);
    if (item == 0) throw Error("array has unsupported dtype '" + e.dtype + "'");
    // No array can hold more elements than the bytes that are left.
    const std::size_t available = offset <= payload.size() ? payload.size() - offset : 0;
    const std::size_t size = item * elementCount(e.shape, available / item);
    // (An empty array may be described beyond the end of the data, where
    // there is nothing to point at.)
    if (offset > payload.size()) throw Error("array is larger than its data");
    e.bytes.assign(payload.begin() + std::ptrdiff_t(offset), payload.begin() + std::ptrdiff_t(offset + size));
    offset += padded(size);
    entries_.insert_or_assign(d.at("name").get<std::string>(), std::move(e));
  }
}

const Arrays::Entry& Arrays::entry(std::string_view name) const {
  const auto it = entries_.find(name);
  if (it == entries_.end()) throw Error("missing array '" + std::string(name) + "'");
  return it->second;
}

void Arrays::convert(const Entry& entry, std::string_view toDtype, void* out) {
  if (entry.dtype == toDtype) {
    std::memcpy(out, entry.bytes.data(), entry.bytes.size());
    return;
  }
  const std::size_t count = entry.bytes.size() / itemSize(entry.dtype);
  withType(entry.dtype, [&](auto source) {
    withType(toDtype, [&](auto target) {
      using S = decltype(source);
      using T = decltype(target);
      auto* dst = static_cast<T*>(out);
      for (std::size_t i = 0; i < count; ++i) {
        S value;
        std::memcpy(&value, entry.bytes.data() + i * sizeof(S), sizeof(S));  // may be unaligned
        dst[i] = static_cast<T>(value);
      }
    });
  });
}

std::vector<std::size_t> Arrays::shape(std::string_view name) const { return entry(name).shape; }

std::vector<Vec3> Arrays::points(std::string_view name) const {
  requireColumns(name, 3);
  const std::vector<double> flat = get<double>(name);
  std::vector<Vec3> out(flat.size() / 3);
  std::memcpy(static_cast<void*>(out.data()), flat.data(), flat.size() * sizeof(double));
  return out;
}

void Arrays::requireColumns(std::string_view name, std::size_t columns) const {
  const Entry& e = entry(name);
  if (e.shape.size() != 2 || e.shape[1] != columns)
    throw Error("array '" + std::string(name) + "' must have shape N x " + std::to_string(columns));
}

void Arrays::addPoints(std::string name, std::span<const Vec3> points) {
  static_assert(sizeof(Vec3) == 3 * sizeof(double));
  add<double>(std::move(name), {points.empty() ? nullptr : points.data()->data(), points.size() * 3},
              {points.size(), 3});
}

Json Arrays::descriptors() const {
  Json out = Json::array();
  for (const auto& [name, e] : entries_)
  {
    Json d;
    d["name"] = name;
    d["dtype"] = e.dtype;
    d["shape"] = e.shape;
    out.push_back(std::move(d));
  }
  return out;
}

std::vector<std::byte> Arrays::payload() const {
  std::vector<std::byte> out;
  for (const auto& [name, e] : entries_) {
    out.insert(out.end(), e.bytes.begin(), e.bytes.end());
    out.resize(padded(out.size()));
  }
  return out;
}

// --- CommandRegistry ------------------------------------------------------------

void CommandRegistry::add(std::string name, std::string help, Command command) {
  commands_.insert_or_assign(std::move(name), Entry{std::move(help), std::move(command)});
}

Reply CommandRegistry::call(std::string_view name, const Json& args, const Arrays& arrays) const {
  const auto it = commands_.find(name);
  if (it == commands_.end())
    throw Error("unknown command '" + std::string(name) + "' (the command 'help' lists all)");
  return it->second.command(args, arrays);
}

std::vector<std::pair<std::string, std::string>> CommandRegistry::list() const {
  std::vector<std::pair<std::string, std::string>> out;
  for (const auto& [name, entry] : commands_) out.emplace_back(name, entry.help);
  return out;
}

CommandRegistry::Wire CommandRegistry::callWire(std::string_view header,
                                                std::span<const std::byte> payload) const {
  try {
    const Json request = Json::parse(header);
    const Json args = request.value("args", Json::object());
    const Reply reply = call(request.at("cmd").get<std::string>(), args,
                             Arrays(request.value("arrays", Json()), payload));
    Json response;
    response["ok"] = true;
    response["result"] = reply.result;
    response["arrays"] = reply.arrays.descriptors();
    return {response.dump(), reply.arrays.payload()};
  } catch (const std::exception& e) {
    Json response;
    response["ok"] = false;
    response["error"] = e.what();
    return {response.dump(), {}};
  }
}

CommandRegistry& commands() {
  static CommandRegistry registry;
  return registry;
}

}  // namespace af

#if defined(__EMSCRIPTEN__)
#include <emscripten.h>

#include <cstdlib>

// The single entry point for JavaScript (see web/af.js): run a command given
// in wire form.  Returns a malloc'ed block that the caller frees:
//   [u32 header size][u32 payload size][header][padding to 8][payload]
extern "C" EMSCRIPTEN_KEEPALIVE std::uint8_t* af_call(const char* header, const std::uint8_t* payload,
                                                     std::uint32_t payloadSize) {
  const auto wire = af::commands().callWire(
      header, {reinterpret_cast<const std::byte*>(payload), payloadSize});
  const std::uint32_t headerSize = std::uint32_t(wire.header.size());
  const std::uint32_t replySize = std::uint32_t(wire.payload.size());
  const std::size_t payloadOffset = (8 + std::size_t(headerSize) + 7) & ~std::size_t(7);
  auto* block = static_cast<std::uint8_t*>(std::malloc(payloadOffset + replySize));
  std::memcpy(block, &headerSize, 4);
  std::memcpy(block + 4, &replySize, 4);
  std::memcpy(block + 8, wire.header.data(), headerSize);
  if (replySize) std::memcpy(block + payloadOffset, wire.payload.data(), replySize);
  return block;
}
#endif
