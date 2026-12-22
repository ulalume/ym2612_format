// GIN, a patch as JSON, and GINPKG, a ZIP archive with a patch and its history.
//
// GIN leaves out what belongs to playback: DAC, LFO switch and rate, speakers,
// and the operators' key-on switches. Files that hold them are read without.
#include "fields.hpp"
#include "formats.hpp"
#include "json.hpp"
#include "macros.hpp"

#include <miniz.h>

#include <memory>
#include <optional>
#include <stdexcept>

namespace ym2612_format {

namespace {

constexpr struct {
  const char *key;
  uint8_t Operator::*value;
} kOperatorKeys[] = {
    {"attack_rate", &Operator::ar},
    {"decay_rate", &Operator::dr},
    {"sustain_rate", &Operator::sr},
    {"release_rate", &Operator::rr},
    {"sustain_level", &Operator::sl},
    {"total_level", &Operator::tl},
    {"key_scale", &Operator::ks},
    {"multiple", &Operator::ml},
    {"detune", &Operator::dt},
    {"ssg_type_envelope_control", &Operator::ssg},
};

/// Optional parts of a macro; absent when they have the default value.
constexpr struct {
  const char *key;
  uint8_t Macro::*value;
} kMacroKeys[] = {
    {"loop", &Macro::loop},
    {"release", &Macro::release},
    {"speed", &Macro::speed},
    {"delay", &Macro::delay},
};

uint8_t byte(const Json &json) { return uint8_t(json.integer(0, 255)); }

Operator read_operator(const Json &json) {
  Operator op;
  for (auto [key, value] : kOperatorKeys)
    op.*value = byte(json.at(key));
  op.ssg_enable = json.at("ssg_enable").boolean();
  op.am = json.at("amplitude_modulation_enable").boolean();
  return op;
}

Json write_operator(const Operator &op) {
  Json::Object json;
  for (auto [key, value] : kOperatorKeys)
    json[key] = op.*value;
  json["ssg_enable"] = op.ssg_enable;
  json["amplitude_modulation_enable"] = op.am;
  return json;
}

Macro read_macro(const Json &json) {
  Macro macro;
  for (const Json &value : json.at("values").array())
    macro.values.push_back(value.integer(INT32_MIN, INT32_MAX));
  for (auto [key, value] : kMacroKeys)
    if (auto *number = json.find(key))
      macro.*value = byte(*number);
  if (auto *type = json.find("type"))
    macro.type = static_cast<MacroType>(type->integer(0, 2));
  return macro;
}

Json write_macro(const Macro &macro) {
  Json::Object json;
  json["values"] = Json::Array(macro.values.begin(), macro.values.end());
  for (auto [key, value] : kMacroKeys)
    if (macro.*value != Macro{}.*value)
      json[key] = macro.*value;
  if (macro.type != MacroType::Sequence)
    json["type"] = static_cast<int>(macro.type);
  return json;
}

template <class Macros, size_t N>
Macros read_macros(const Json &json, const MacroField<Macros> (&fields)[N]) {
  Macros macros;
  for (auto [name, member] : fields)
    if (auto *macro = json.find(name))
      macros.*member = read_macro(*macro);
  return macros;
}

template <class Macros, size_t N>
Json write_macros(const Macros &macros, const MacroField<Macros> (&fields)[N]) {
  Json::Object json;
  for (auto [name, member] : fields)
    if (!(macros.*member).empty())
      json[name] = write_macro(macros.*member);
  return json;
}

Patch read_patch(const Json &json, const std::string &fallback_name) {
  Patch patch{.name = json.at("name").string()};
  if (patch.name.empty())
    patch.name = fallback_name;
  const Json &channel = json.at("channel");
  patch.ams = byte(channel.at("amplitude_modulation_sensitivity"));
  patch.fms = byte(channel.at("frequency_modulation_sensitivity"));
  const Json &instrument = json.at("instrument");
  patch.feedback = byte(instrument.at("feedback"));
  patch.algorithm = byte(instrument.at("algorithm"));
  const Json::Array &operators = instrument.at("operators").array();
  for (size_t i = 0; i < 4; ++i)
    patch.operators[i] = read_operator(operators.at(i));

  if (auto *macros = json.find("macros")) {
    if (auto *channel_macros = macros->find("channel"))
      patch.macros = read_macros(*channel_macros, kChannelMacros);
    if (auto *list = macros->find("operators"))
      for (size_t i = 0; i < std::min<size_t>(4, list->array().size()); ++i)
        patch.operator_macros[i] =
            read_macros(list->array()[i], kOperatorMacros);
  }
  return patch;
}

} // namespace

ParseResult parse_gin(const Source &in) {
  try {
    return ParseOk{{read_patch(Json::parse(as_text(in.data)), in.name)}, {}};
  } catch (const std::exception &e) {
    return Error{std::string("JSON parse error: ") + e.what()};
  }
}

Bytes write_gin(const Patch &patch) {
  Json::Array operators, operator_macros;
  for (const Operator &op : patch.operators)
    operators.push_back(write_operator(op));

  Json::Object macros;
  if (!patch.macros.empty())
    macros["channel"] = write_macros(patch.macros, kChannelMacros);
  bool any = false;
  for (const OperatorMacros &om : patch.operator_macros) {
    operator_macros.push_back(write_macros(om, kOperatorMacros));
    any = any || !om.empty();
  }
  if (any)
    macros["operators"] = std::move(operator_macros);

  Json::Object json = {
      {"name", patch.name},
      {"channel",
       Json::Object{{"amplitude_modulation_sensitivity", patch.ams},
                    {"frequency_modulation_sensitivity", patch.fms}}},
      {"instrument", Json::Object{{"feedback", patch.feedback},
                                  {"algorithm", patch.algorithm},
                                  {"operators", std::move(operators)}}},
  };
  if (!macros.empty())
    json["macros"] = std::move(macros);
  const std::string text = Json(std::move(json)).dump(true);
  return {text.begin(), text.end()};
}

// ---- GINPKG ----
// current.gin is the patch. history.json names the older versions, each in
// <uuid>.gin, with their timestamps.

ParseResult parse_ginpkg(const Source &in) {
  mz_zip_archive archive{};
  if (!mz_zip_reader_init_mem(&archive, in.data.data(), in.data.size(), 0))
    return Error{"Failed to open GINPKG as ZIP"};
  std::unique_ptr<mz_zip_archive, void (*)(mz_zip_archive *)> close(
      &archive, [](mz_zip_archive *a) { mz_zip_reader_end(a); });

  auto read_entry = [&](const std::string &name) -> std::optional<Bytes> {
    size_t size = 0;
    auto *data = static_cast<uint8_t *>(
        mz_zip_reader_extract_file_to_heap(&archive, name.c_str(), &size, 0));
    if (!data)
      return std::nullopt;
    Bytes bytes(data, data + size);
    mz_free(data);
    return bytes;
  };

  std::vector<Patch> patches;
  auto add = [&](const Bytes &data, std::string timestamp) {
    ParseResult result = parse_gin({data, in.name, in.chosen});
    if (is_ok(result)) {
      // The timestamp becomes part of file names.
      std::replace(timestamp.begin(), timestamp.end(), ':', '-');
      patches.push_back(get_ok(result).patches[0]);
      patches.back().name += "_" + timestamp;
    }
    return result;
  };

  auto current = read_entry("current.gin");
  if (!current)
    return Error{"GINPKG missing current.gin"};

  std::vector<std::string> warnings;
  std::string current_timestamp = "current";
  std::vector<std::pair<std::string, std::string>> versions; // uuid, timestamp
  if (auto history = read_entry("history.json")) {
    auto text = [](const Json *json, const char *key) {
      auto *value = json ? json->find(key) : nullptr;
      return value ? value->string() : std::string{};
    };
    try {
      const Json json = Json::parse(as_text(*history));
      if (auto timestamp = text(json.find("current"), "timestamp");
          !timestamp.empty())
        current_timestamp = timestamp;
      if (auto *list = json.find("versions"))
        for (const Json &version : list->array())
          versions.emplace_back(text(&version, "uuid"),
                                text(&version, "timestamp"));
    } catch (const std::exception &e) {
      warnings.push_back(std::string("Failed to parse history.json: ") +
                         e.what());
    }
  }

  auto result = add(*current, current_timestamp);
  if (!is_ok(result))
    return Error{"Failed to parse current.gin: " + get_error(result).message};
  for (const auto &[uuid, timestamp] : versions) {
    if (uuid.empty() || timestamp.empty())
      continue;
    auto snapshot = read_entry(uuid + ".gin");
    if (!snapshot)
      warnings.push_back("Missing snapshot " + uuid + ".gin");
    else if (!is_ok(add(*snapshot, timestamp)))
      warnings.push_back("Failed to parse snapshot " + uuid + ".gin");
  }
  return ParseOk{std::move(patches), std::move(warnings)};
}

} // namespace ym2612_format
