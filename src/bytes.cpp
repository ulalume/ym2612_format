#include "bytes.hpp"

#include <miniz.h>

namespace ym2612_format {

Bytes inflate(ByteView data, Deflate format) {
  constexpr size_t kMaxSize = 256u << 20;
  Bytes out;
  auto collect = [](const void *chunk, int size, void *user) -> int {
    auto &bytes = *static_cast<Bytes *>(user);
    auto *begin = static_cast<const uint8_t *>(chunk);
    if (bytes.size() + static_cast<size_t>(size) > kMaxSize)
      return 0;
    bytes.insert(bytes.end(), begin, begin + size);
    return 1;
  };
  size_t size = data.size();
  int flags = format == Deflate::Zlib ? TINFL_FLAG_PARSE_ZLIB_HEADER : 0;
  if (tinfl_decompress_mem_to_callback(data.data(), &size, collect, &out,
                                       flags) != 1)
    out.clear();
  return out;
}

} // namespace ym2612_format
