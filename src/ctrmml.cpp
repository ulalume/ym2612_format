// ctrmml instrument definitions:
//   @N fm ALG FB ; name
//   AR DR SR RR SL TL KS ML DT SSG    four rows; SSG is 100 higher with AM
// ALG and FB may also stand on a line of their own.
#include "fields.hpp"
#include "formats.hpp"
#include "text.hpp"

#include <cmath>
#include <cstdio>

namespace ym2612_format {

namespace {

constexpr Field kColumns[] = {Field::AR, Field::DR, Field::SR, Field::RR,
                              Field::SL, Field::TL, Field::KS, Field::ML,
                              Field::DT, Field::SSG};
constexpr int kAm = 100;

struct Instrument {
  Patch patch;
  std::string number;
  bool has_algorithm = false;
  size_t rows = 0;

  void set_algorithm(const std::vector<int> &values) {
    has_algorithm = !values.empty();
    patch.algorithm = has_algorithm ? to_byte(values[0]) : 0;
    patch.feedback = values.size() > 1 ? to_byte(values[1]) : 0;
  }
  void add_row(const std::vector<int> &values) {
    Operator &op = patch.operators[kSignalOrder[rows++]];
    for (size_t i = 0; i < std::size(kColumns); ++i)
      set_field(op, kColumns[i], to_byte(values[i]));
    const int ssg = values[std::size(kColumns) - 1];
    op.am = ssg >= kAm;
    set_field(op, Field::SSG, uint8_t(op.am ? ssg - kAm : ssg));
  }
};

/// "@N fm ALG FB"; empty for another definition.
std::optional<Instrument> read_header(std::string_view line,
                                      std::string_view comment,
                                      const std::string &file_name) {
  line = trim(line.substr(1));
  const std::optional<int> number = take_integer(line);
  auto [type, values] = split_word(line);
  if (!number || lower(type) != "fm")
    return std::nullopt;
  Instrument instrument;
  instrument.number = std::to_string(*number);
  instrument.set_algorithm(integers(values));
  instrument.patch.name =
      comment.empty()
          ? numbered_name(file_name, "instrument", instrument.number)
          : std::string(comment);
  return instrument;
}

// ---- Pitch macro ----

/// Two decimals at most. The macro counts 128 steps to the semitone.
std::string semitones(int32_t value) {
  char text[32];
  std::snprintf(text, sizeof(text), "%.2f",
                std::round(value / 128.0 * 100) / 100);
  std::string_view digits(text);
  digits = digits.substr(0, digits.find_last_not_of('0') + 1);
  if (digits.ends_with('.'))
    digits.remove_suffix(1);
  return std::string(digits == "-0" ? "0" : digits);
}

/// The nodes of an @M definition: "value:ticks" for a held value and
/// "start>end:ticks" for a slope, with "|" at the loop point.
std::string pitch_nodes(const Macro &macro) {
  const auto &values = macro.values;
  const size_t speed = std::max<size_t>(1, macro.speed);
  const size_t loop = macro.loop == 255 ? values.size() : macro.loop;
  auto step = [&](size_t i) { return int64_t{values[i]} - values[i - 1]; };
  std::string out;
  for (size_t begin = 0, end; begin < values.size(); begin = end) {
    end = begin + 1;
    while (end < values.size() && end != loop && step(end) == step(begin + 1))
      ++end;
    if (begin == loop)
      out += "| ";
    out += semitones(values[begin]);
    if (values[begin] != values[end - 1])
      out += ">" + semitones(values[end - 1]);
    if (const size_t ticks = (end - begin) * speed; ticks > 1)
      out += ":" + std::to_string(ticks);
    out += " ";
  }
  return out;
}

} // namespace

ParseResult parse_mml(const Source &in) {
  std::vector<Patch> patches;
  std::vector<std::string> warnings;
  std::optional<Instrument> open;
  auto drop = [&] {
    if (open)
      warnings.push_back("Instrument @" + open->number +
                         " does not contain 4 operator rows, skipping");
    open.reset();
  };

  std::string_view text = as_text(in.data);
  while (!text.empty()) {
    std::string_view line;
    std::tie(line, text) = split(text, "\n");
    auto [code, comment] = split(line, ";");
    code = trim(code);
    if (code.starts_with('@')) {
      drop();
      open = read_header(code, trim(comment), in.name);
      continue;
    }
    if (!open)
      continue;
    const std::vector<int> values = integers(code);
    if (!open->has_algorithm && values.size() >= 2) {
      open->set_algorithm(values);
    } else if (values.size() >= std::size(kColumns)) {
      open->add_row(values);
      if (open->rows == 4) {
        patches.push_back(std::move(open->patch));
        open.reset();
      }
    }
  }
  drop();
  if (patches.empty())
    return Error{"No MML instrument definitions found"};
  return ParseOk{std::move(patches), std::move(warnings)};
}

Bytes write_mml(const Patch &patch) {
  std::string out;
  auto column = [&](int value, size_t width) {
    const std::string digits = std::to_string(value);
    out.append(width - std::min(width, digits.size()), ' ');
    out += digits;
  };

  // The name is a comment, which ends at a line break.
  std::string name = patch.name.empty() ? "Instrument" : patch.name;
  std::replace(name.begin(), name.end(), '\n', ' ');
  std::replace(name.begin(), name.end(), '\r', ' ');
  out += "@1 fm ; " + name + "\n; ALG  FB\n";
  column(patch.algorithm, 5);
  column(patch.feedback, 4);
  out += "\n;  AR  DR  SR  RR  SL  TL  KS  ML  DT SSG\n";
  for (size_t row = 0; row < 4; ++row) {
    const Operator &op = patch.operators[kSignalOrder[row]];
    for (Field field : kColumns)
      column(get_field(op, field) + (field == Field::SSG && op.am ? kAm : 0),
             field == Field::AR ? 5 : 4);
    out += " ; OP" + std::to_string(row + 1) + "\n";
  }

  if (patch.ams || patch.fms) {
    out += "; ";
    if (patch.lfo_enable)
      out += "'lforate " + std::to_string(patch.lfo_frequency + 1) + "' ";
    out += "'lfo " + std::to_string(patch.ams) + " " +
           std::to_string(patch.fms) + "' ; LFO\n";
  }
  if (!patch.left || !patch.right)
    out +=
        "; p" + std::to_string(patch.left * 2 + patch.right) + " ; Panning\n";
  // An @M holds pitches, not the steps between them.
  const Macro &pitch = patch.macros.pitch;
  if (!pitch.empty() && pitch.type == MacroType::Sequence && pitch.mode == 0)
    out += "; @M1 " + pitch_nodes(pitch) + "; pitch\n";
  return {out.begin(), out.end()};
}

} // namespace ym2612_format
