#include "ym2612_format/c_api.h"

#include "ym2612_format/converter.hpp"

#include "json.hpp"

#include <cstdlib>
#include <cstring>
#include <stdexcept>

using namespace ym2612_format;

namespace {

/// malloc-owned copy with a NUL byte after it.
template <class T> T *copy(const void *data, size_t size) {
  auto *out = static_cast<char *>(std::malloc(size + 1));
  if (!out)
    throw std::runtime_error("Out of memory");
  if (size)
    std::memcpy(out, data, size);
  out[size] = '\0';
  return reinterpret_cast<T *>(out);
}

char *copy_string(const std::string &s) {
  return copy<char>(s.data(), s.size());
}

/// Runs `body`; an exception becomes null and a message in `error`.
template <class Body>
auto guard(char **error, Body body) noexcept -> decltype(body()) {
  try {
    return body();
  } catch (const std::exception &e) {
    if (error) {
      const size_t size = std::strlen(e.what()) + 1;
      *error = static_cast<char *>(std::malloc(size));
      if (*error)
        std::memcpy(*error, e.what(), size);
    }
    return nullptr;
  }
}

Format format_named(const std::string &name) {
  if (auto format = format_from_string(name))
    return *format;
  throw std::runtime_error("Unknown format '" + name + "'");
}

/// Throws the message of a failed parse; the result has at least one patch.
/// Without `format`, the extension of `name` is the hint.
ParseOk parse_patches(const uint8_t *data, size_t size, const char *name,
                      const char *format) {
  const std::string file = name ? name : "";
  std::optional<Format> hint;
  if (format)
    hint = format_named(format);
  else if (size_t dot = file.find_last_of("./\\");
           dot != file.npos && file[dot] == '.')
    hint = format_from_string(file.substr(dot));
  ParseResult result = parse(data, size, hint, file);
  if (!is_ok(result))
    throw std::runtime_error(get_error(result).message);
  if (get_ok(result).patches.empty())
    throw std::runtime_error("No patches found");
  return get_ok(result);
}

} // namespace

extern "C" {

const char *ym2612_version(void) { return YM2612_FORMAT_VERSION; }

char *ym2612_formats_json(void) {
  return guard(nullptr, [] {
    Json::Array formats;
    for (const FormatInfo &info : all_formats()) {
      Json::Array extensions = {info.extension};
      extensions.insert(extensions.end(), info.aliases.begin(),
                        info.aliases.end());
      formats.push_back(Json::Object{{"format", info.extension},
                                     {"name", info.name},
                                     {"extension", info.extension},
                                     {"extensions", std::move(extensions)},
                                     {"can_read", info.can_read},
                                     {"can_write", info.can_write},
                                     {"is_text", info.is_text}});
    }
    return copy_string(Json(std::move(formats)).dump(false));
  });
}

char *ym2612_parse_json(const uint8_t *data, size_t size, const char *name,
                        const char *format, char **error) {
  return guard(error, [&] {
    const ParseOk parsed = parse_patches(data, size, name, format);
    Json::Array patches;
    for (const Patch &patch : parsed.patches)
      patches.push_back(
          Json::Object{{"name", patch.name},
                       {"algorithm", patch.algorithm},
                       {"feedback", patch.feedback},
                       {"has_macros", patch.has_macros()},
                       {"mml", get_ok(serialize_text(Format::Mml, patch))}});
    return copy_string(
        Json(Json::Object{{"patches", std::move(patches)},
                          {"warnings", Json::Array(parsed.warnings.begin(),
                                                   parsed.warnings.end())}})
            .dump(false));
  });
}

uint8_t *ym2612_convert(const uint8_t *data, size_t size, const char *name,
                        const char *format, size_t index,
                        const char *target_format, size_t *out_size,
                        char **error) {
  if (out_size)
    *out_size = 0;
  return guard(error, [&] {
    if (!target_format)
      throw std::runtime_error("Target format is required");
    const Format target = format_named(target_format);
    const ParseOk parsed = parse_patches(data, size, name, format);
    if (index >= parsed.patches.size())
      throw std::runtime_error(
          "Patch index " + std::to_string(index) + " out of range (" +
          std::to_string(parsed.patches.size()) + " patches)");
    const SerializeResult result = serialize(target, parsed.patches[index]);
    if (!is_ok(result))
      throw std::runtime_error(get_error(result).message);
    const auto &bytes = get_ok(result);
    auto *out = copy<uint8_t>(bytes.data(), bytes.size());
    if (out_size)
      *out_size = bytes.size();
    return out;
  });
}

void ym2612_free(void *ptr) { std::free(ptr); }

} // extern "C"
