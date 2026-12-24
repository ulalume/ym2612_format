// The JSON the library reads and writes. Strings are bytes: what is not UTF-8
// in a file name or patch name stays as it is.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace ym2612_format {

/// The accessors throw std::runtime_error for a value of another type.
class Json {
public:
  using Array = std::vector<Json>;
  using Object = std::map<std::string, Json, std::less<>>;

  Json() = default;
  Json(bool value) : value_(value) {}
  Json(double value) : value_(value) {}
  Json(int value) : value_(double(value)) {}
  Json(const char *value) : value_(std::string(value)) {}
  Json(std::string value) : value_(std::move(value)) {}
  Json(Array value) : value_(std::move(value)) {}
  Json(Object value) : value_(std::move(value)) {}

  static Json parse(std::string_view text);
  /// Indented by two spaces per level and ending in a line break, or on one
  /// line.
  std::string dump(bool indented) const;

  bool is_string() const;
  bool boolean() const;
  /// Fractions are cut off, and values are limited to low-high.
  int32_t integer(int32_t low, int32_t high) const;
  const std::string &string() const;
  const Array &array() const;
  const Json &at(std::string_view key) const;
  /// Null when this is no object or has no such key.
  const Json *find(std::string_view key) const;

private:
  template <class T> const T &get(const char *error) const;
  void write(std::string &out, int depth) const;

  std::variant<std::nullptr_t, bool, double, std::string, Array, Object> value_;
};

} // namespace ym2612_format
