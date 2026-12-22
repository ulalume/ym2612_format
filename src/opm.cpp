// VOPM / MiOPMdrv bank for the YM2151. Per instrument:
//   @:number name
//   LFO: LFRQ AMD PMD WF NFRQ
//   CH: PAN FL CON AMS PMS SLOT NE
//   M1, C1, M2, C2: AR D1R D2R RR D1L TL KS MUL DT1 DT2 AMS-EN
// "//" starts a comment.
#include "fields.hpp"
#include "formats.hpp"
#include "text.hpp"

namespace ym2612_format {

namespace {

constexpr Field kColumns[] = {Field::AR, Field::DR,     Field::SR, Field::RR,
                              Field::SL, Field::TL,     Field::KS, Field::ML,
                              Field::DT, Field::Unused, Field::AM};
constexpr size_t kSecondDetune = 9;
constexpr size_t kRequiredColumns = 9;
constexpr int kAllSlots = 120;

/// Labels of the operator lines, in register order.
constexpr std::string_view kOperators[] = {"m1", "m2", "c1", "c2"};

struct Instrument {
  Patch patch;
  std::vector<int> lfo = {0, 0, 0, 0, 0}; ///< LFRQ AMD PMD WF NFRQ
  int operators = 0;
};

/// Patches made for the OPM use the LFO through a global depth, which the
/// YM2612 lacks: without it the sensitivities have no effect.
Patch finish(Instrument &instrument) {
  Patch patch = std::move(instrument.patch);
  const auto &lfo = instrument.lfo;
  if (lfo[1] <= 0)
    patch.ams = 0;
  if (lfo[2] <= 0)
    patch.fms = 0;
  if (lfo[0] > 0 || lfo[1] > 0 || lfo[2] > 0) {
    patch.lfo_enable = true;
    // 256 rates to 8; the two chips have no rate in common.
    patch.lfo_frequency = to_byte(lfo[0] / 32);
  }
  return patch;
}

} // namespace

ParseResult parse_opm(const Source &in) {
  std::string_view text = as_text(in.data);
  std::string_view head = text.substr(0, 4096);
  auto has = [&](std::string_view s) { return head.find(s) != head.npos; };
  if (!has("MiOPMdrv") && !(has("@:") && (has("\nM1:") || has("\nC1:"))))
    return Error{"Not an OPM/MiOPMdrv file"};

  std::vector<Patch> patches;
  std::vector<std::string> warnings;
  auto warn = [&](bool condition, const char *message) {
    if (condition &&
        std::find(warnings.begin(), warnings.end(), message) == warnings.end())
      warnings.push_back(message);
  };
  std::optional<Instrument> open;
  auto close = [&] {
    if (!open)
      return;
    if (open->operators < 4)
      warnings.push_back("Instrument '" + open->patch.name + "' has only " +
                         std::to_string(open->operators) +
                         " operator lines; remaining slots left at defaults");
    patches.push_back(finish(*open));
    open.reset();
  };

  while (!text.empty()) {
    std::string_view line;
    std::tie(line, text) = split(text, "\n");
    line = split(line, "//").first;
    if (line.find(':') == line.npos)
      continue;
    auto [label, body] = split(line, ":");
    const std::string tag = lower(trim(label));

    if (tag == "@") {
      close();
      open.emplace();
      auto [number, name] = split_word(body);
      const std::vector<int> value = integers(number);
      open->patch.name =
          name.empty()
              ? numbered_name(in.name, "instrument",
                              std::to_string(value.empty() ? 0 : value[0]))
              : std::string(name);
      continue;
    }
    if (!open)
      continue;
    Patch &patch = open->patch;
    std::vector<int> values = integers(body);

    if (tag == "lfo") {
      values.resize(5);
      warn(
          std::any_of(values.begin(), values.end(), [](int v) { return v; }),
          "LFO LFRQ approximated to OPN2 lfo_frequency (OPM 0-255 \xE2\x86\x92 "
          "OPN2 0-7; absolute rates differ); AMD/PMD/WF/NFRQ have no "
          "OPN2 equivalent and were discarded");
      open->lfo = std::move(values);
    } else if (tag == "ch" && values.size() >= 5) {
      // PAN is not read: it is 64 for a centered instrument, which is not a
      // register value.
      patch.feedback = to_byte(values[1]);
      patch.algorithm = to_byte(values[2]);
      patch.ams = to_byte(values[3]);
      patch.fms = to_byte(values[4]);
      values.resize(7);
      warn(values[5] != kAllSlots && values[5] != 0,
           "SLOT mask is OPM-only; all four YM2612 operators will be keyed");
      warn(values[6] != 0, "NE (noise enable) is OPM-only and was discarded");
    } else if (values.size() >= kRequiredColumns) {
      auto op_tag =
          std::find(std::begin(kOperators), std::end(kOperators), tag);
      if (op_tag == std::end(kOperators))
        continue;
      values.resize(std::size(kColumns));
      Operator &op = patch.operators[size_t(op_tag - std::begin(kOperators))];
      for (size_t i = 0; i < std::size(kColumns); ++i)
        set_field(op, kColumns[i], to_byte(values[i]));
      warn(values[kSecondDetune] != 0,
           "DT2 is OPM-only and was discarded (YM2612 has no DT2)");
      ++open->operators;
    }
  }
  close();
  if (patches.empty())
    return Error{"No OPM instrument definitions found"};
  return ParseOk{std::move(patches), std::move(warnings)};
}

} // namespace ym2612_format
