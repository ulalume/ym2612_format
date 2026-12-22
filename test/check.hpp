#pragma once

#include "ym2612_format/converter.hpp"

#include <iostream>
#include <sstream>
#include <string>

using namespace ym2612_format;
using Bytes = std::vector<uint8_t>;

inline int failures = 0;

/// Reports a false condition and goes on.
#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition)) {                                                        \
      ++failures;                                                              \
      std::cerr << __FILE__ << ":" << __LINE__ << ": " << #condition << "\n";  \
    }                                                                          \
  } while (0)

/// Prints the outcome; the exit code of a test program.
inline int finish() {
  std::cout << (failures ? "FAILED\n" : "ok\n");
  return failures != 0;
}

inline Bytes bytes(const std::string &s) { return {s.begin(), s.end()}; }

/// Bytes from "0A FF ..."
inline Bytes hex(const std::string &digits) {
  std::istringstream in(digits);
  Bytes out;
  for (unsigned value; in >> std::hex >> value;)
    out.push_back(static_cast<uint8_t>(value));
  return out;
}

inline void append(Bytes &out, const Bytes &more) {
  out.insert(out.end(), more.begin(), more.end());
}

/// Appends the low `size` bytes, little-endian.
inline void append(Bytes &out, uint64_t value, int size) {
  for (int i = 0; i < size; ++i)
    out.push_back(static_cast<uint8_t>(value >> (8 * i)));
}

inline ParseResult read(Format format, const Bytes &data) {
  return parse_as(format, data.data(), data.size(), "name");
}
inline ParseResult read(Format format, const std::string &text) {
  return read(format, bytes(text));
}

/// The only patch of a file, or a default one after a failed check.
inline Patch single(const ParseResult &result) {
  bool ok = is_ok(result) && get_ok(result).patches.size() == 1;
  CHECK(ok);
  if (!is_ok(result))
    std::cerr << "  " << get_error(result).message << "\n";
  return ok ? get_ok(result).patches[0] : Patch{};
}

inline Bytes write(Format format, const Patch &patch) {
  auto result = serialize(format, patch);
  CHECK(is_ok(result));
  return is_ok(result) ? get_ok(result) : Bytes{};
}
