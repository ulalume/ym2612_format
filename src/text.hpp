// Helpers for text.
#pragma once

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

namespace ym2612_format {

inline std::string lower(std::string_view text) {
  std::string result(text);
  std::transform(result.begin(), result.end(), result.begin(),
                 [](unsigned char c) { return char(std::tolower(c)); });
  return result;
}

} // namespace ym2612_format
