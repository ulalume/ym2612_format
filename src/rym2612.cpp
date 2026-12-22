// RYM2612 preset: XML with <PARAM id="..." value="..."/> elements.
#include "fields.hpp"
#include "formats.hpp"

#include <cmath>
#include <cstdlib>

namespace ym2612_format {

namespace {

/// The operator parameters the preset stores with the values of the chip.
constexpr struct {
  const char *id;
  uint8_t Operator::*value;
} kParameters[] = {
    {"AR", &Operator::ar}, {"D1R", &Operator::dr}, {"D2R", &Operator::sr},
    {"RR", &Operator::rr}, {"RS", &Operator::ks},
};

/// The text between `before` and the next quote; empty when it is missing.
std::string quoted(const std::string &xml, const std::string &before) {
  const size_t at = xml.find(before);
  if (at == xml.npos)
    return {};
  const size_t begin = at + before.size(), end = xml.find('"', begin);
  return end == xml.npos ? "" : xml.substr(begin, end - begin);
}

} // namespace

ParseResult parse_rym2612(const Source &in) {
  const std::string xml(in.data.begin(), in.data.end());
  if (xml.find("<PARAM id=\"") == xml.npos)
    return Error{"Not a RYM2612 preset (no <PARAM> entries found)"};

  /// Limited to `low`-`high`; 0 or the nearest limit when missing.
  auto number = [&](const std::string &id, double low, double high) {
    const std::string text = quoted(xml, "<PARAM id=\"" + id + "\" value=\"");
    const double value = std::strtod(text.c_str(), nullptr);
    return std::isnan(value) ? low : std::clamp(value, low, high);
  };
  auto byte = [&](const std::string &id) {
    return static_cast<uint8_t>(number(id, 0, 255));
  };

  Patch patch{.name = quoted(xml, "patchName=\"")};
  if (patch.name.empty())
    patch.name = in.name;
  patch.lfo_enable = byte("LFO_Enable");
  patch.lfo_frequency = byte("LFO_Speed");
  patch.ams = byte("AMS");
  patch.fms = byte("FMS");
  patch.algorithm = static_cast<uint8_t>(number("Algorithm", 1, 8) - 1);
  patch.feedback = byte("Feedback");

  for (size_t i = 0; i < 4; ++i) {
    Operator &op = patch.operators[kSignalOrder[i]];
    const std::string prefix = "OP" + std::to_string(i + 1);
    for (auto [id, value] : kParameters)
      op.*value = byte(prefix + id);
    // Levels count upwards, and the velocity adds to the total level.
    op.sl = static_cast<uint8_t>(15 - int(number(prefix + "D2L", 0, 15)));
    const double level = number(prefix + "TL", -1000, 1000) +
                         number(prefix + "Vel", -1000, 1000);
    op.tl =
        static_cast<uint8_t>(127 - std::clamp(std::round(level), 0.0, 127.0));
    op.ml = static_cast<uint8_t>(
        std::round(number(prefix + "MUL", 0, 15000) / 1000));
    const int detune = static_cast<int>(number(prefix + "DT", -128, 127));
    if (std::abs(detune) <= 3)
      op.dt = static_cast<uint8_t>(detune < 0 ? 4 - detune : detune);
    const uint8_t ssg = byte(prefix + "SSGEG"); // 0 is off
    if (ssg >= 1 && ssg <= 8)
      set_field(op, Field::SSG, uint8_t(7 + ssg));
    op.am = byte(prefix + "AM");
  }
  return ParseOk{{patch}, {}};
}

} // namespace ym2612_format
