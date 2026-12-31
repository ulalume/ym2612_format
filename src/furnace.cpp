// Furnace instruments (.fui) and modules (.fur, read only).
#include "fields.hpp"
#include "formats.hpp"
#include "macros.hpp"

#include "ym2612_format/detune.hpp"

#include <list>
#include <optional>

namespace ym2612_format {

namespace {

constexpr int kFmOpn = 1; ///< Instrument type
/// Version of the instruments written, the first with an instant release.
constexpr uint16_t kVersion = 182;
/// The version from which ADSR and LFO macros count in fractions. Those are not
/// read.
constexpr uint16_t kFixedPointMacros = 245;
/// The first version with this format. Files with a smaller number were written
/// by this library before 0.7.0; their macros are in another layout.
constexpr uint16_t kFirstVersion = 127;
constexpr uint8_t kEndOfMacros = 255;
constexpr size_t kMacroHeader = 8; ///< Bytes before the values
/// Bytes per macro value: unsigned 8, signed 8, signed 16, signed 32 bits.
constexpr size_t kValueSizes[] = {1, 1, 2, 4};
constexpr std::string_view kModuleMagic = "-Furnace module-";

// ---- Macros ----

MacroType macro_type(uint8_t format) {
  return static_cast<MacroType>((format >> 1) & 3);
}

/// From a volume to a TL macro or back. TL macros, of ADSR and LFO ones the
/// range, were volumes before version 167.
void invert_volume(Macro &tl) {
  const size_t count = tl.type == MacroType::Sequence ? tl.values.size() : 2;
  for (size_t i = 0; i < std::min(count, tl.values.size()); ++i)
    tl.values[i] ^= 0x7F;
}

/// One macro of a feature.
struct StoredMacro {
  uint8_t code;
  Macro macro; ///< Empty when its values have another meaning
  ByteView bytes;
};

/// The next macro of a feature; empty after the last one.
std::optional<StoredMacro> next_macro(Reader &reader, size_t header_size,
                                      uint16_t version) {
  const ByteView all = reader.rest;
  Reader header{reader.take(header_size)};
  if (header.rest.size() < kMacroHeader || header.rest[0] == kEndOfMacros)
    return std::nullopt;
  StoredMacro stored{.code = header.u8()};
  Macro &macro = stored.macro;
  const size_t length = header.u8();
  macro.loop = header.u8();
  macro.release = header.u8();
  macro.mode = header.u8();
  // Shown in the editor, type, instant release, and value type in bits 6-7
  const uint8_t format = header.u8();
  macro.type = macro_type(format);
  macro.instant_release = format & 8;
  macro.delay = header.u8();
  macro.speed = header.u8();
  const int type = format >> 6;
  const size_t size = kValueSizes[type];
  if (reader.rest.size() < length * size)
    return std::nullopt;
  for (size_t i = 0; i < length; ++i) {
    const uint32_t value = reader.integer(size);
    macro.values.push_back(type == 1   ? static_cast<int8_t>(value)
                           : type == 2 ? static_cast<int16_t>(value)
                                       : static_cast<int32_t>(value));
  }
  if (length == 0 ||
      (macro.type != MacroType::Sequence && version >= kFixedPointMacros))
    macro = {};
  stored.bytes = all.first(all.size() - reader.rest.size());
  return stored;
}

/// The member for the macro with a code; null for a parameter that the YM2612
/// lacks.
template <class Macros, size_t N>
Macro Macros::*member_for(uint8_t code, const MacroField<Macros> (&fields)[N]) {
  for (const auto &field : fields)
    if (field.code == code)
      return field.member;
  return nullptr;
}

/// The size of the macro headers, then the macros.
template <class Macros, size_t N>
Macros read_macros(Reader reader, uint16_t version,
                   const MacroField<Macros> (&fields)[N]) {
  Macros macros;
  const size_t header_size = reader.u16();
  while (auto stored = next_macro(reader, header_size, version))
    if (auto member = member_for(stored->code, fields))
      macros.*member = std::move(stored->macro);
  return macros;
}

void append_macro(Bytes &out, uint8_t code, const Macro &macro,
                  size_t header_size) {
  // The length is one byte, and 255 as loop or release point means none.
  const size_t length = std::min<size_t>(macro.values.size(), 255);
  auto [low, high] =
      std::minmax_element(macro.values.begin(), macro.values.end());
  const bool fits8 = *low >= -128 && *high <= 127;
  const bool fits16 = *low >= -32768 && *high <= 32767;
  const uint8_t type = !fits16 ? 3 : !fits8 ? 2 : *low < 0 ? 1 : 0;
  const uint8_t format = uint8_t(type << 6 | macro.instant_release << 3 |
                                 int(macro.type) << 1 | 1);
  out.insert(out.end(), {code, uint8_t(length), macro.loop, macro.release,
                         macro.mode, format, macro.delay, macro.speed});
  out.resize(out.size() + header_size - kMacroHeader);
  for (size_t i = 0; i < length; ++i)
    append(out, static_cast<uint32_t>(macro.values[i]), kValueSizes[type]);
}

/// Puts `macros` in place of those that `feature` holds. A macro that reads the
/// same keeps its bytes, and so does one that is not read.
template <class Macros, size_t N>
void set_macros(Bytes &feature, uint16_t version, const Macros &macros,
                const MacroField<Macros> (&fields)[N]) {
  const Macros before = read_macros(Reader{feature}, version, fields);
  if (macros == before)
    return;
  Reader reader{feature};
  size_t header_size = reader.u16();
  if (header_size < kMacroHeader)
    header_size = kMacroHeader, reader.rest = {};
  Bytes out;
  append(out, static_cast<uint32_t>(header_size), 2);
  while (auto stored = next_macro(reader, header_size, version)) {
    auto member = member_for(stored->code, fields);
    if (!member || macros.*member == before.*member)
      out.insert(out.end(), stored->bytes.begin(), stored->bytes.end());
  }
  for (auto [code, name, member] : fields)
    if (macros.*member != before.*member && !(macros.*member).empty())
      append_macro(out, code, macros.*member, header_size);
  out.push_back(kEndOfMacros);
  feature = std::move(out);
}

// ---- Feature list: FINS files and INS2 blocks ----

OperatorMacros read_operator_macros(Reader reader, uint16_t version) {
  OperatorMacros macros = read_macros(reader, version, kOperatorMacros);
  if (version < 167)
    invert_volume(macros.tl);
  return macros;
}

/// Linear, with 7 for the second zero of the register.
uint8_t detune_from_file(uint8_t value) {
  return value == 7 ? 4 : detune_from_linear(value);
}
uint8_t detune_to_file(uint8_t dt) {
  return dt == 4 ? 7 : detune_to_linear(dt);
}

/// Bytes before the operators.
size_t fm_header(uint16_t version) { return version >= 224 ? 5 : 4; }

/// Operators are stored as the registers $30-$90, except for a linear detune,
/// and one byte of parameters the YM2612 lacks.
bool read_fm(Reader reader, uint16_t version, Patch &patch) {
  if (reader.rest.size() < 4)
    return false;
  const size_t operators = reader.u8() & 0x0F;
  const uint8_t alg_fb = reader.u8(), ams_fms = reader.u8();
  patch.algorithm = (alg_fb >> 4) & 7;
  patch.feedback = alg_fb & 7;
  patch.fms = ams_fms & 7;
  patch.ams = (ams_fms >> 3) & 3;
  reader.take(fm_header(version) - 3);
  const int count = operators >= 1 && operators <= 4 ? int(operators) : 4;
  for (int i = 0; i < count; ++i) {
    if (reader.rest.size() < 8)
      return false;
    load_registers(patch, reader.take(8).first(7), 0x30 + i * 4, 16);
    Operator &op = patch.operators[static_cast<size_t>(i)];
    op.dt = detune_from_file(op.dt);
  }
  return true;
}

ParseResult read_features(Reader reader, uint16_t version,
                          const std::string &fallback_name) {
  Patch patch;
  bool has_fm = false, has_name = false;
  while (reader.rest.size() >= 4) {
    const std::string code = reader.string(2);
    const size_t size = reader.u16();
    if (reader.rest.size() < size)
      return Error{"FUI feature block overruns data"};
    Reader feature{reader.take(size)};
    if (code == "NA") {
      patch.name = feature.c_string();
      has_name = true;
    } else if (code == "FM") {
      has_fm = read_fm(feature, version, patch);
    } else if (code == "MA" && version >= kFirstVersion) {
      patch.macros = read_macros(feature, version, kChannelMacros);
    } else if (code[0] == 'O' && code[1] >= '1' && code[1] <= '4' &&
               version >= kFirstVersion) {
      patch.operator_macros[size_t(code[1] - '1')] =
          read_operator_macros(feature, version);
    } else if (code == "EN") {
      break;
    }
  }
  if (!has_name)
    patch.name = fallback_name;
  if (!has_fm)
    return Error{"FUI file has no FM feature block"};
  return ParseOk{{std::move(patch)}, {}};
}

/// Sets the bits that a patch has a value for.
void set_fm(Bytes &feature, uint16_t version, const Patch &patch) {
  auto set = [](uint8_t &byte, int bits, int value) {
    byte = static_cast<uint8_t>((byte & ~bits) | value);
  };
  Patch before;
  read_fm(Reader{feature}, version, before);
  set(feature[1], 0x77, patch.algorithm << 4 | patch.feedback);
  set(feature[2], 0x1F, patch.ams << 3 | patch.fms);
  Patch linear = patch;
  for (Operator &op : linear.operators) {
    op.dt = detune_to_file(op.dt);
    op.ssg = op.ssg_enable ? op.ssg : 0;
  }
  for (size_t i = 0; i < 4; ++i) {
    if (patch.operators[i] == before.operators[i])
      continue;
    const int reg = 0x30 + int(i) * 4;
    Bytes values;
    append_registers(values, linear, 7, reg, 16);
    for (size_t j = 0; j < values.size(); ++j)
      set(feature[fm_header(version) + i * 8 + j],
          register_bits(reg + int(j) * 16), values[j]);
  }
}

/// Appends the features `old` with `patch` in them. What a patch does not hold
/// stays as it is.
void append_features(Bytes &out, ByteView old, uint16_t version,
                     const Patch &patch) {
  struct Feature {
    std::string code;
    Bytes data;
    bool added = false;
  };
  std::vector<Feature> features;
  Reader reader{old};
  while (reader.rest.size() >= 4 && !starts_with(reader.rest, "EN")) {
    Feature &feature = features.emplace_back(reader.string(2));
    const ByteView data = reader.take(reader.u16());
    feature.data.assign(data.begin(), data.end());
  }
  // The last one with a code is the one that is read.
  auto find = [&](const std::string &code, const Bytes &fresh) -> Bytes & {
    for (size_t i = features.size(); i-- > 0;)
      if (features[i].code == code)
        return features[i].data;
    return features.emplace_back(code, fresh, true).data;
  };

  Bytes &name = find("NA", {0});
  if (Reader{name}.c_string() != patch.name) {
    // A feature holds at most 65535 bytes.
    name.assign(patch.name.begin(), patch.name.end());
    name.resize(std::min<size_t>(name.size(), 65534));
    name.push_back(0);
  }

  // Four operators, all enabled; those at the output follow the volume.
  Bytes fresh(fm_header(version) + 4 * 8);
  fresh[0] = 0xF4;
  for (size_t i = 0; i < 4; ++i)
    fresh[fm_header(version) + i * 8 + 4] = 0x40;
  Bytes &fm = find("FM", fresh);
  if (fm.size() < fresh.size() || (fm[0] & 0x0F) != 4)
    fm = fresh;
  set_fm(fm, version, patch);

  const Bytes no_macros = {kMacroHeader, 0};
  set_macros(find("MA", no_macros), version, patch.macros, kChannelMacros);
  for (size_t i = 0; i < 4; ++i) {
    OperatorMacros macros = patch.operator_macros[i];
    if (version < 167)
      invert_volume(macros.tl);
    set_macros(find("O" + std::to_string(i + 1), no_macros), version, macros,
               kOperatorMacros);
  }
  std::erase_if(features, [&](const Feature &feature) {
    return feature.added && (feature.data == no_macros ||
                             (feature.data == Bytes{0} && !old.empty()));
  });

  size_t size = 0;
  for (const Feature &feature : features)
    size += 4 + feature.data.size();
  const size_t old_size = old.size() - reader.rest.size();
  for (Feature &feature : features) {
    // Samples and wavetables follow the features: a count, that many numbers,
    // and that many offsets in the file.
    if ((feature.code == "SL" || feature.code == "WL") && !feature.data.empty())
      for (size_t at = 1 + feature.data[0]; at + 4 <= feature.data.size();
           at += 4) {
        const uint32_t offset =
            Reader{ByteView(feature.data).subspan(at)}.u32();
        Bytes moved;
        append(moved,
               offset ? static_cast<uint32_t>(offset + size - old_size) : 0, 4);
        std::copy(moved.begin(), moved.end(),
                  feature.data.begin() + ptrdiff_t(at));
      }
    out.insert(out.end(), feature.code.begin(), feature.code.end());
    append(out, static_cast<uint32_t>(feature.data.size()), 2);
    out.insert(out.end(), feature.data.begin(), feature.data.end());
  }
  if (old.empty())
    out.insert(out.end(), {'E', 'N', 0, 0});
  out.insert(out.end(), reader.rest.begin(), reader.rest.end());
}

// ---- Instrument files before Furnace 127 ----

/// The macros of every kind of instrument, from the byte after the FM
/// parameters. A field is stored for all macros of a group in turn.
void read_old_macros(Reader reader, uint16_t version, Patch &patch) {
  using Group = std::vector<Macro *>;
  std::list<Macro> unused; // of parameters that the YM2612 lacks
  auto other = [&] { return &unused.emplace_back(); };

  ChannelMacros &m = patch.macros;
  const Group first = {&m.volume, &m.arpeggio, &m.duty, &m.wave};
  const Group second = {&m.pitch, &m.ex1, &m.ex2, &m.ex3};
  const Group third = {&m.algorithm, &m.feedback, &m.fms, &m.ams};
  const Group fourth = {&m.pan_left, &m.pan_right, &m.phase_reset, &m.ex4,
                        other(),     other(),      other(),        other()};
  std::array<Group, 4> operators, extras;
  for (size_t i = 0; i < 4; ++i) {
    OperatorMacros &o = patch.operator_macros[i];
    operators[i] = {&o.am, &o.ar,   &o.dr, &o.ml, &o.rr,  &o.sl,
                    &o.tl, other(), &o.rs, &o.dt, &o.d2r, &o.ssg};
    extras[i] = {other(), other(), other(), other(),
                 other(), other(), other(), other()};
  }
  auto joined = [](std::initializer_list<Group> groups) {
    Group all;
    for (const Group &group : groups)
      all.insert(all.end(), group.begin(), group.end());
    return all;
  };

  auto lengths = [&](const Group &group) {
    for (Macro *macro : group)
      macro->values.resize(uint8_t(reader.u32()));
  };
  auto field = [&](const Group &group, uint8_t Macro::*member, size_t size) {
    for (Macro *macro : group)
      macro->*member = uint8_t(reader.integer(size));
  };
  auto types = [&](const Group &group) {
    for (Macro *macro : group)
      macro->type = macro_type(reader.u8());
  };
  auto values = [&](const Group &group, size_t size) {
    for (Macro *macro : group)
      for (int32_t &value : macro->values)
        value = static_cast<int32_t>(reader.integer(size));
  };

  reader.take(4 + 24 + 16); // Game Boy, C64 and Amiga parameters
  const Group basic = version >= 17 ? joined({first, second}) : first;
  lengths(basic);
  field(basic, &Macro::loop, 4);
  const bool fixed_notes = reader.u8() && version < 112;
  reader.take(3);
  values(basic, 4);
  if (version >= 29) {
    lengths(third);
    field(third, &Macro::loop, 4);
    types(joined({basic, third}));
    values(third, 4);
    for (const Group &group : operators) {
      lengths(group);
      field(group, &Macro::loop, 4);
      types(group);
    }
    for (const Group &group : operators)
      values(group, 1);
  }
  if (version >= 44) {
    field(joined({basic, third}), &Macro::release, 4);
    for (const Group &group : operators)
      field(group, &Macro::release, 4);
  }
  if (version >= 61) {
    for (const Group &group : extras) {
      lengths(group);
      field(group, &Macro::loop, 4);
      field(group, &Macro::release, 4);
      types(group);
    }
    for (const Group &group : extras)
      values(group, 1);
  }
  reader.take(version >= 63 ? 8 : 0); // OPL drums
  if (version >= 67 && reader.u8())
    reader.take(120 * (4 + 2));       // sample map
  reader.take(version >= 73 ? 8 : 0); // Namco 163
  if (version >= 76) {
    lengths(fourth);
    field(fourth, &Macro::loop, 4);
    field(fourth, &Macro::release, 4);
    types(fourth);
    values(fourth, 4);
    reader.take(4 + 4 + 4 + 32); // FDS
  }
  reader.take(version >= 77 ? 2 : 0);  // OPZ
  reader.take(version >= 79 ? 17 : 0); // wavetable synthesizer
  if (version >= 84) {
    Group others = joined({basic, third, fourth});
    std::erase(others, &m.arpeggio);
    field(others, &Macro::mode, 1);
  }
  reader.take(version >= 89 ? 1 : 0);  // C64
  reader.take(version >= 93 ? 32 : 0); // MultiPCM
  reader.take(version >= 104 ? 2 : 0); // Sound Unit
  if (version >= 105)
    reader.take(size_t{reader.u8()} * 3); // Game Boy sequence
  reader.take(version >= 106 ? 2 : 0);    // Game Boy
  reader.take(version >= 107 ? 13 : 0);   // ES5506
  reader.take(version >= 109 ? 7 : 0);    // SNES
  if (version >= 111) {
    const Group channel = joined({basic, third, fourth});
    field(channel, &Macro::speed, 1);
    field(channel, &Macro::delay, 1);
    for (size_t i = 0; i < 4; ++i) {
      const Group all = joined({operators[i], extras[i]});
      field(all, &Macro::speed, 1);
      field(all, &Macro::delay, 1);
    }
  }

  Macro &arpeggio = m.arpeggio;
  const size_t length = arpeggio.values.size();
  for (int32_t &value : arpeggio.values)
    value = fixed_notes ? value ^ 1 << 30 : version < 31 ? value - 12 : value;
  // Fixed notes that neither loop nor hold end on the note that is played.
  if (fixed_notes && length < 255 &&
      (arpeggio.loop >= length ||
       (arpeggio.release > arpeggio.loop && arpeggio.release < length)))
    arpeggio.values.push_back(0);
  for (OperatorMacros &macros : patch.operator_macros)
    invert_volume(macros.tl);

  for (const auto &field : kChannelMacros)
    if (Macro &macro = m.*field.member; macro.empty())
      macro = {};
  for (OperatorMacros &macros : patch.operator_macros)
    for (const auto &field : kOperatorMacros)
      if (Macro &macro = macros.*field.member; macro.empty())
        macro = {};
}

ParseResult read_old_instrument(const Source &in) {
  constexpr Field kOperator[] = {Field::AM, Field::AR, Field::DR, Field::ML,
                                 Field::RR, Field::SL, Field::TL, Field::Unused,
                                 Field::KS, Field::DT, Field::SR, Field::SSG};
  constexpr size_t kOperatorSize = 32;

  if (in.data.size() < 24)
    return Error{"Not a legacy FUI format"};
  const uint16_t version = Reader{in.data.subspan(16)}.u16();
  const uint32_t offset = Reader{in.data.subspan(20)}.u32();
  if (offset >= in.data.size())
    return Error{"Legacy FUI header index is invalid"};
  Reader reader{in.data.subspan(offset)};
  if (reader.rest.size() < 8 || reader.string(4) != "INST")
    return Error{"Legacy FUI is missing an INST block"};
  const uint32_t size = reader.u32();
  if (size != 0 && size <= reader.rest.size())
    reader.rest = reader.rest.first(size);
  if (reader.rest.size() < 3)
    return Error{"Legacy FUI instrument block is too short"};
  reader.u16(); // version again
  if (reader.u8() != kFmOpn)
    return Error{"Legacy FUI instrument is not FM (OPN)"};
  reader.u8();
  Patch patch{.name = reader.c_string()};
  if (patch.name.empty())
    patch.name = in.name;
  if (reader.rest.size() < 8)
    return Error{"Legacy FUI FM block lacks required data"};
  patch.algorithm = reader.u8() & 7;
  patch.feedback = reader.u8() & 7;
  patch.fms = reader.u8() & 7;
  patch.ams = reader.u8() & 3;
  reader.take(4);
  for (Operator &op : patch.operators) {
    if (reader.rest.size() < 20)
      break;
    load_fields(op, kOperator, reader.take(kOperatorSize));
    op.dt = detune_from_file(op.dt);
    if (!op.ssg_enable)
      op.ssg = 0;
  }
  read_old_macros(reader, version, patch);
  return ParseOk{{std::move(patch)}, {}};
}

// ---- Modules ----

/// The FM instrument at `offset`; empty for another instrument or block.
std::optional<Patch> read_module_instrument(ByteView module, uint32_t offset) {
  if (offset >= module.size() || !starts_with(module.subspan(offset), "INS2"))
    return std::nullopt;
  Reader reader{module.subspan(offset)};
  reader.take(4);
  reader.rest = reader.take(reader.u32());
  const uint16_t version = reader.u16();
  if (reader.u16() != kFmOpn)
    return std::nullopt;
  const ParseResult result = read_features(reader, version, "");
  if (!is_ok(result))
    return std::nullopt;
  return get_ok(result).patches[0];
}

/// Offsets of the instruments, from the info block of version 240 on.
std::vector<uint32_t> instrument_offsets(Reader reader) {
  constexpr uint8_t kInstruments = 4; // element type
  for (int i = 0; i < 8; ++i)
    reader.c_string();        // titles and authors
  reader.take(4 + 1 + 4 + 2); // tuning, automatic name, volume, channels
  const size_t chips = reader.u16();
  reader.take(chips * 16);
  reader.take(size_t{reader.u32()} * 4 + 1); // patchbay
  std::vector<uint32_t> offsets;
  while (uint8_t type = reader.u8()) {
    const size_t count = reader.u32();
    Reader list{reader.take(count * 4)};
    while (type == kInstruments && !list.rest.empty())
      offsets.push_back(list.u32());
  }
  return offsets;
}

/// The same from the info block of versions 127-239.
std::vector<uint32_t> old_instrument_offsets(Reader reader) {
  reader.take(4 + 4 + 2 + 2 + 2); // speeds, rate, lengths, highlights
  const size_t count = reader.u16();
  reader.take(2 + 2 + 4);    // wavetable, sample and pattern counts
  reader.take(32 * 3 + 128); // chips: ids, volumes, panning, flags
  reader.c_string();         // title
  reader.c_string();         // author
  reader.take(4 + 20);       // tuning, compatibility flags
  std::vector<uint32_t> offsets(count);
  for (uint32_t &offset : offsets)
    offset = reader.u32();
  return offsets;
}

} // namespace

ParseResult parse_fui(const Source &in) {
  if (starts_with(in.data, "-Furnace instr.-"))
    return read_old_instrument(in);
  if (in.data.size() < 8 || !starts_with(in.data, "FINS"))
    return Error{"Not a FUI file"};
  Reader reader{in.data.subspan(4)};
  const uint16_t version = reader.u16();
  if (reader.u16() != kFmOpn)
    return Error{"FUI instrument is not FM (OPN)"};
  return read_features(reader, version, in.name);
}

Bytes write_fui(const Patch &patch) {
  Bytes out = {'F', 'I', 'N', 'S', kVersion, 0, kFmOpn, 0};
  append_features(out, {}, kVersion, patch);
  return out;
}

Bytes write_fui_over(const Patch &patch, ByteView file) {
  const uint16_t version =
      Reader{file.subspan(std::min<size_t>(4, file.size()))}.u16();
  if (!starts_with(file, "FINS") || version < kFirstVersion ||
      !is_ok(parse_fui({file, patch.name, true})))
    return write_fui(patch);
  Bytes out(file.begin(), file.begin() + 8);
  append_features(out, file.subspan(8), version, patch);
  return out;
}

ParseResult parse_fur(const Source &in) {
  Bytes inflated;
  ByteView module = in.data;
  if (!starts_with(module, kModuleMagic)) {
    inflated = inflate(module, Deflate::Zlib);
    module = inflated;
  }
  if (!starts_with(module, kModuleMagic))
    return Error{"Not a Furnace module file"};
  Reader reader{module.subspan(kModuleMagic.size())};
  const uint16_t version = reader.u16();
  if (version < 127)
    return Error{"FUR version " + std::to_string(version) +
                 " is too old (need >= 127)"};
  reader.u16();
  const uint32_t info = reader.u32();
  if (info >= module.size() || module.size() - info < 8)
    return Error{"FUR info pointer out of range"};
  reader.rest = module.subspan(info);
  const std::string block = reader.string(4);
  reader.u32(); // block size
  std::vector<uint32_t> offsets;
  if (block == "INF2")
    offsets = instrument_offsets(reader);
  else if (block == "INFO")
    offsets = old_instrument_offsets(reader);
  else
    return Error{"FUR file has unknown info block: " + block};

  std::vector<Patch> patches;
  for (uint32_t offset : offsets)
    if (auto patch = read_module_instrument(module, offset)) {
      if (patch->name.empty())
        patch->name = numbered_name(in.name, "instrument",
                                    std::to_string(patches.size()));
      patches.push_back(std::move(*patch));
    }
  if (patches.empty())
    return Error{"No FM (OPN) instruments found in FUR module"};
  return ParseOk{std::move(patches), {}};
}

} // namespace ym2612_format
