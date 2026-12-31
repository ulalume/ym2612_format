// GIN, a patch as JSON.
//
// It leaves out what belongs to playback: DAC, LFO switch and rate, speakers,
// and the operators' key-on switches. Files that hold them are read without.
#include "fields.hpp"
#include "formats.hpp"
#include "json.hpp"
#include "macros.hpp"

#include <algorithm>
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
    {"loop", &Macro::loop},   {"release", &Macro::release},
    {"speed", &Macro::speed}, {"delay", &Macro::delay},
    {"mode", &Macro::mode},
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
  if (auto *instant = json.find("instant_release"))
    macro.instant_release = instant->boolean();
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
  if (macro.instant_release)
    json["instant_release"] = true;
  return json;
}

template <class Macros, size_t N>
Macros read_macros(const Json &json, const MacroField<Macros> (&fields)[N]) {
  Macros macros;
  for (auto [code, name, member] : fields)
    if (auto *macro = json.find(name))
      macros.*member = read_macro(*macro);
  return macros;
}

template <class Macros, size_t N>
Json write_macros(const Macros &macros, const MacroField<Macros> (&fields)[N]) {
  Json::Object json;
  for (auto [code, name, member] : fields)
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

} // namespace ym2612_format
