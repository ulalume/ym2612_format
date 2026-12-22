// Helpers for the line-based formats.
#pragma once

#include <algorithm>
#include <cctype>
#include <charconv>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace ym2612_format {

inline constexpr std::string_view kSpace = " \t\r\n\v\f";

inline std::string_view trim(std::string_view text) {
  text.remove_prefix(std::min(text.find_first_not_of(kSpace), text.size()));
  return text.substr(0, text.find_last_not_of(kSpace) + 1);
}

/// The text before and after the first `separator`; the second part is empty
/// when there is none.
inline std::pair<std::string_view, std::string_view>
split(std::string_view text, std::string_view separator) {
  const size_t at = text.find(separator);
  if (at == text.npos)
    return {text, {}};
  return {text.substr(0, at), text.substr(at + separator.size())};
}

/// The first word and the text after it.
inline std::pair<std::string_view, std::string_view>
split_word(std::string_view text) {
  text = trim(text);
  const size_t end = std::min(text.find_first_of(kSpace), text.size());
  return {text.substr(0, end), trim(text.substr(end))};
}

/// Takes the integer at the start off `text`.
inline std::optional<int> take_integer(std::string_view &text) {
  int value = 0;
  auto [end, error] =
      std::from_chars(text.data(), text.data() + text.size(), value);
  if (error != std::errc{})
    return std::nullopt;
  text.remove_prefix(static_cast<size_t>(end - text.data()));
  return value;
}

/// The integers at the start, separated by spaces or commas.
inline std::vector<int> integers(std::string_view text) {
  std::vector<int> values;
  while (true) {
    const size_t next = text.find_first_not_of(" \t\r\n\v\f,");
    text.remove_prefix(std::min(next, text.size()));
    const std::optional<int> value = take_integer(text);
    if (!value)
      return values;
    values.push_back(*value);
  }
}

inline std::string lower(std::string_view text) {
  std::string result(text);
  std::transform(result.begin(), result.end(), result.begin(),
                 [](unsigned char c) { return char(std::tolower(c)); });
  return result;
}

} // namespace ym2612_format
