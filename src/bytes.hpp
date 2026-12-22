// Reading, writing and inflating bytes.
#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ym2612_format {

using Bytes = std::vector<uint8_t>;
using ByteView = std::span<const uint8_t>;

inline std::string_view as_text(ByteView data) {
  return {reinterpret_cast<const char *>(data.data()), data.size()};
}

inline bool starts_with(ByteView data, std::string_view magic) {
  return as_text(data).starts_with(magic);
}

/// Takes little-endian values off the front of `rest`; a byte past the end
/// reads as 0.
struct Reader {
  ByteView rest;

  /// The next `size` bytes, or fewer at the end.
  ByteView take(size_t size) {
    ByteView taken = rest.first(std::min(size, rest.size()));
    rest = rest.subspan(taken.size());
    return taken;
  }
  uint32_t integer(size_t size) {
    uint32_t value = 0;
    int shift = 0;
    for (uint8_t byte : take(size)) {
      value |= uint32_t{byte} << shift;
      shift += 8;
    }
    return value;
  }
  uint8_t u8() { return static_cast<uint8_t>(integer(1)); }
  uint16_t u16() { return static_cast<uint16_t>(integer(2)); }
  uint32_t u32() { return integer(4); }

  std::string string(size_t size) { return std::string(as_text(take(size))); }
  /// A string up to a NUL byte or the end.
  std::string c_string() {
    auto end = std::find(rest.begin(), rest.end(), uint8_t{0});
    std::string text(rest.begin(), end);
    take(text.size() + 1);
    return text;
  }
};

/// Appends the low `size` bytes of `value`, little-endian.
inline void append(Bytes &out, uint32_t value, size_t size) {
  for (size_t i = 0; i < size; ++i)
    out.push_back(static_cast<uint8_t>(value >> (8 * i)));
}

enum class Deflate { Zlib, Raw };

/// The inflated data; empty when it is damaged or larger than 256 MB.
Bytes inflate(ByteView data, Deflate format);

} // namespace ym2612_format
