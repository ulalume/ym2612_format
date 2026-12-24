#include "json.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

namespace ym2612_format {

template <class T> const T &Json::get(const char *error) const {
  if (auto *value = std::get_if<T>(&value_))
    return *value;
  throw std::runtime_error(error);
}

bool Json::is_string() const {
  return std::holds_alternative<std::string>(value_);
}

bool Json::boolean() const { return get<bool>("not a bool"); }

const std::string &Json::string() const {
  return get<std::string>("not a string");
}

const Json::Array &Json::array() const { return get<Array>("not an array"); }

int32_t Json::integer(int32_t low, int32_t high) const {
  return static_cast<int32_t>(
      std::clamp<double>(get<double>("not a number"), low, high));
}

const Json *Json::find(std::string_view key) const {
  auto *object = std::get_if<Object>(&value_);
  if (!object)
    return nullptr;
  auto found = object->find(key);
  return found == object->end() ? nullptr : &found->second;
}

const Json &Json::at(std::string_view key) const {
  get<Object>("not an object");
  if (auto *value = find(key))
    return *value;
  throw std::runtime_error("key not found: " + std::string(key));
}

// ---- Writing ----

static void write_string(std::string &out, const std::string &text) {
  constexpr std::string_view special = "\"\\\b\f\n\r\t", letter = "\"\\bfnrt";
  out += '"';
  for (char c : text) {
    if (size_t i = special.find(c); i != special.npos) {
      out += '\\';
      out += letter[i];
    } else if (static_cast<unsigned char>(c) < 0x20) {
      char code[7];
      std::snprintf(code, sizeof(code), "\\u%04x", c);
      out += code;
    } else {
      out += c;
    }
  }
  out += '"';
}

/// `depth` is negative for one line.
void Json::write(std::string &out, int depth) const {
  auto line = [&](int indent) {
    if (depth >= 0)
      out += '\n' + std::string(static_cast<size_t>(indent) * 2, ' ');
  };
  const int inner = depth < 0 ? depth : depth + 1;
  const char *separator = "";
  if (std::holds_alternative<std::nullptr_t>(value_)) {
    out += "null";
  } else if (auto *boolean = std::get_if<bool>(&value_)) {
    out += *boolean ? "true" : "false";
  } else if (auto *number = std::get_if<double>(&value_)) {
    char digits[32];
    std::snprintf(digits, sizeof(digits), "%.17g", *number);
    out += digits;
  } else if (auto *text = std::get_if<std::string>(&value_)) {
    write_string(out, *text);
  } else if (auto *array = std::get_if<Array>(&value_)) {
    out += '[';
    for (const Json &item : *array) {
      out += separator;
      separator = ",";
      line(inner);
      item.write(out, inner);
    }
    if (!array->empty())
      line(depth);
    out += ']';
  } else if (auto *object = std::get_if<Object>(&value_)) {
    out += '{';
    for (const auto &[key, item] : *object) {
      out += separator;
      separator = ",";
      line(inner);
      write_string(out, key);
      out += depth < 0 ? ":" : ": ";
      item.write(out, inner);
    }
    if (!object->empty())
      line(depth);
    out += '}';
  }
}

std::string Json::dump(bool indented) const {
  std::string out;
  write(out, indented ? 0 : -1);
  if (indented)
    out += '\n';
  return out;
}

// ---- Parsing ----

namespace {

class Parser {
public:
  explicit Parser(std::string_view text) : rest_(text) {}

  Json document() {
    Json value = this->value();
    skip_space();
    if (!rest_.empty())
      fail("trailing data after JSON");
    return value;
  }

private:
  std::string_view rest_;
  int depth_ = 0; // open arrays and objects

  [[noreturn]] static void fail(const std::string &message) {
    throw std::runtime_error(message);
  }
  void skip_space() {
    rest_.remove_prefix(
        std::min(rest_.find_first_not_of(" \t\r\n"), rest_.size()));
  }
  char next() {
    if (rest_.empty())
      fail("unexpected end of JSON");
    const char c = rest_.front();
    rest_.remove_prefix(1);
    return c;
  }
  bool accept(std::string_view token) {
    skip_space();
    if (!rest_.starts_with(token))
      return false;
    rest_.remove_prefix(token.size());
    return true;
  }
  void expect(std::string_view token) {
    if (!accept(token))
      fail("expected '" + std::string(token) + "'");
  }

  Json value() {
    skip_space();
    if (accept("\""))
      return string();
    if (accept("true"))
      return true;
    if (accept("false"))
      return false;
    if (accept("null"))
      return {};
    // The parser recurses, so the stack limits the nesting.
    if (depth_ >= 64)
      fail("nesting too deep");
    ++depth_;
    Json result;
    if (accept("["))
      result = array();
    else if (accept("{"))
      result = object();
    else
      result = number();
    --depth_;
    return result;
  }

  Json::Array array() {
    Json::Array items;
    if (accept("]"))
      return items;
    do
      items.push_back(value());
    while (accept(","));
    expect("]");
    return items;
  }

  Json::Object object() {
    Json::Object items;
    if (accept("}"))
      return items;
    do {
      expect("\"");
      std::string key = string();
      expect(":");
      items[std::move(key)] = value();
    } while (accept(","));
    expect("}");
    return items;
  }

  double number() {
    const std::string digits(
        rest_.substr(0, rest_.find_first_not_of("+-.0123456789eE")));
    char *end = nullptr;
    const double value = std::strtod(digits.c_str(), &end);
    if (digits.empty() || end != digits.c_str() + digits.size())
      fail(std::string("unexpected character: '") + next() + "'");
    rest_.remove_prefix(digits.size());
    return value;
  }

  /// The rest of a string whose opening quote is taken.
  std::string string() {
    std::string text;
    while (true) {
      const char c = next();
      if (c == '"')
        return text;
      if (c != '\\') {
        text += c;
        continue;
      }
      constexpr std::string_view letter = "\"\\/bfnrt",
                                 plain = "\"\\/\b\f\n\r\t";
      const char escape = next();
      if (escape == 'u')
        append_utf8(text, code_point());
      else if (size_t i = letter.find(escape); i != letter.npos)
        text += plain[i];
      else
        fail(std::string("invalid escape: \\") + escape);
    }
  }

  uint32_t hex4() {
    uint32_t value = 0;
    const char *begin = rest_.data();
    auto [end, error] = std::from_chars(
        begin, begin + std::min<size_t>(rest_.size(), 4), value, 16);
    if (error != std::errc{} || end != begin + 4)
      fail("invalid \\u escape");
    rest_.remove_prefix(4);
    return value;
  }

  uint32_t code_point() {
    const uint32_t first = hex4();
    if (first < 0xD800 || first > 0xDBFF || !rest_.starts_with("\\u"))
      return first;
    rest_.remove_prefix(2);
    return 0x10000 + ((first & 0x3FF) << 10) + (hex4() & 0x3FF);
  }

  static void append_utf8(std::string &out, uint32_t code) {
    auto tail = [&](int shift) {
      out += char(0x80 | ((code >> shift) & 0x3F));
    };
    if (code < 0x80) {
      out += char(code);
    } else if (code < 0x800) {
      out += char(0xC0 | code >> 6);
      tail(0);
    } else if (code < 0x10000) {
      out += char(0xE0 | code >> 12);
      tail(6), tail(0);
    } else {
      out += char(0xF0 | code >> 18);
      tail(12), tail(6), tail(0);
    }
  }
};

} // namespace

Json Json::parse(std::string_view text) { return Parser(text).document(); }

} // namespace ym2612_format
