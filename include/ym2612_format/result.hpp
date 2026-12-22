#pragma once

#include "patch.hpp"
#include <cstdint>
#include <string>
#include <variant>
#include <vector>

namespace ym2612_format {

/// Successful parse result containing one or more patches and optional
/// warnings.
struct ParseOk {
  std::vector<Patch> patches;
  std::vector<std::string> warnings;
};

/// A parse or serialize error.
struct Error {
  std::string message;
};

/// Result of a parse operation.
using ParseResult = std::variant<ParseOk, Error>;

/// Result of a serialize operation.
using SerializeResult = std::variant<std::vector<uint8_t>, Error>;

/// Result of a text serialize operation (for text-based formats).
using SerializeTextResult = std::variant<std::string, Error>;

/// True for the first alternative of a result.
template <class T> bool is_ok(const std::variant<T, Error> &result) {
  return result.index() == 0;
}

template <class T> const T &get_ok(const std::variant<T, Error> &result) {
  return std::get<0>(result);
}

template <class T>
const Error &get_error(const std::variant<T, Error> &result) {
  return std::get<1>(result);
}

} // namespace ym2612_format
