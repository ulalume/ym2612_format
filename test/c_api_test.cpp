#include "check.hpp"
#include "ym2612_format/c_api.h"

namespace {

/// An EIF file; the format has no name of its own.
const Bytes kFile = hex("2C 01 01 01 01 14 00 00 00 1F 1F 1F 1F 00 00 00 00"
                        "   00 00 00 00 0F 0F 0F 0F 00 00 00 00");

/// Takes over a string; empty for a null pointer.
std::string take(char *text) {
  std::string copy = text ? text : "";
  ym2612_free(text);
  return copy;
}

bool contains(const std::string &text, const std::string &part) {
  const bool found = text.find(part) != std::string::npos;
  if (!found)
    std::cerr << "  \"" << part << "\" is not in " << text << "\n";
  return found;
}

void formats() {
  CHECK(contains(ym2612_version(), "."));
  const std::string json = take(ym2612_formats_json());
  CHECK(contains(json, "\"format\":\"vgm\""));
  CHECK(contains(json, "\"extensions\":[\"vgm\",\"vgz\"]"));
  CHECK(contains(json, "\"name\":\"VGM/VGZ register log\""));
  for (const char *key : {"can_read", "can_write", "is_text"}) {
    CHECK(contains(json, "\"" + std::string(key) + "\":true"));
    CHECK(key == std::string("can_read") ||
          contains(json, "\"" + std::string(key) + "\":false"));
  }
}

void parse_json() {
  const struct {
    const char *name, *format;
  } calls[] = {{"a.b/lead.eif", nullptr},
               {"lead", "eif"},
               {"lead.dmp", "eif"},
               {"a.dmp/lead", nullptr}};
  for (const auto &[name, format] : calls) {
    char *error = nullptr;
    const std::string json = take(
        ym2612_parse_json(kFile.data(), kFile.size(), name, format, &error));
    CHECK(!error);
    CHECK(contains(json, "\"name\":\"" + std::string(name) + "\""));
    CHECK(contains(json, "\"algorithm\":4"));
    CHECK(contains(json, "\"feedback\":5"));
    CHECK(contains(json, "\"has_macros\":false"));
    CHECK(contains(json, "\"mml\":\"@1 fm ; " + std::string(name) + "\\n"));
    CHECK(contains(json, "\"warnings\":[]"));
  }
}

void convert() {
  size_t size = 0;
  char *error = nullptr;
  uint8_t *out = ym2612_convert(kFile.data(), kFile.size(), nullptr, nullptr, 0,
                                "eif", &size, &error);
  CHECK(!error && out && Bytes(out, out + size) == kFile);
  ym2612_free(out);
  out = ym2612_convert(kFile.data(), kFile.size(), "x", nullptr, 0, ".MML",
                       &size, nullptr);
  CHECK(out && Bytes(out, out + 10) == bytes("@1 fm ; x\n"));
  ym2612_free(out);
}

void errors() {
  const struct {
    size_t size, index;
    const char *format, *target, *message;
  } cases[] = {{0, 0, nullptr, "tfi", "Empty data"},
               {9, 0, nullptr, "tfi", "Unable to detect format"},
               {9, 0, "eif", "tfi", "Not an EIF file"},
               {29, 0, "nope", "tfi", "Unknown format 'nope'"},
               {29, 0, nullptr, "nope", "Unknown format 'nope'"},
               {29, 0, nullptr, "vgm", "does not support writing"},
               {29, 0, nullptr, nullptr, "Target format is required"},
               {29, 1, nullptr, "tfi", "index 1 out of range (1 patches)"},
               {29, 5, nullptr, "tfi", "index 5 out of range (1 patches)"}};
  for (const auto &[length, index, format, target, message] : cases) {
    size_t size = 123;
    char *error = nullptr;
    CHECK(!ym2612_convert(kFile.data(), length, "x", format, index, target,
                          &size, &error));
    CHECK(size == 0 && contains(take(error), message));
  }
  CHECK(!ym2612_parse_json(nullptr, 0, nullptr, nullptr, nullptr));
}

} // namespace

int main() {
  formats();
  parse_json();
  convert();
  errors();
  return finish();
}
