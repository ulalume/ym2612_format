// Furnace instruments (.fui) and modules (.fur, read only).
#include "fields.hpp"
#include "formats.hpp"
#include "macros.hpp"

#include "ym2612_format/detune.hpp"

#include <optional>

namespace ym2612_format {

namespace {

constexpr int kFmOpn = 1; ///< Instrument type
constexpr uint8_t kEndOfMacros = 255;
/// Bytes per macro value: unsigned 8, signed 8, signed 16, signed 32 bits.
constexpr size_t kValueSizes[] = {1, 1, 2, 4};
constexpr std::string_view kModuleMagic = "-Furnace module-";

// ---- Macros ----

template <class Macros, size_t N>
void read_macros(Reader reader, Macros &macros,
                 const MacroField<Macros> (&fields)[N]) {
  while (true) {
    const uint8_t code = reader.u8();
    if (code == kEndOfMacros || reader.rest.size() < 7)
      return;
    Macro macro;
    const size_t length = reader.u8();
    macro.loop = reader.u8();
    macro.release = reader.u8();
    reader.u8();                        // mode
    const uint8_t format = reader.u8(); // value type in bits 6-7
    macro.type = static_cast<MacroType>((format >> 1) & 3);
    macro.delay = reader.u8();
    macro.speed = reader.u8();
    const int type = format >> 6;
    const size_t size = kValueSizes[type];
    if (reader.rest.size() < length * size)
      return;
    for (size_t i = 0; i < length; ++i) {
      const uint32_t value = reader.integer(size);
      macro.values.push_back(type == 1   ? static_cast<int8_t>(value)
                             : type == 2 ? static_cast<int16_t>(value)
                                         : static_cast<int32_t>(value));
    }
    if (code < N)
      macros.*fields[code].member = std::move(macro);
  }
}

template <class Macros, size_t N>
Bytes write_macros(const Macros &macros,
                   const MacroField<Macros> (&fields)[N]) {
  Bytes out;
  for (size_t code = 0; code < N; ++code) {
    const Macro &macro = macros.*fields[code].member;
    if (macro.empty())
      continue;
    // The length is one byte, and 255 as loop or release point means none.
    const size_t length = std::min<size_t>(macro.values.size(), 255);
    auto [low, high] =
        std::minmax_element(macro.values.begin(), macro.values.end());
    const bool fits8 = *low >= -128 && *high <= 127;
    const bool fits16 = *low >= -32768 && *high <= 32767;
    const uint8_t type = !fits16 ? 3 : !fits8 ? 2 : *low < 0 ? 1 : 0;
    const uint8_t format = uint8_t(type << 6 | int(macro.type) << 1);
    out.insert(out.end(), {uint8_t(code), uint8_t(length), macro.loop,
                           macro.release, 0, format, macro.delay, macro.speed});
    for (size_t i = 0; i < length; ++i)
      append(out, static_cast<uint32_t>(macro.values[i]), kValueSizes[type]);
  }
  out.push_back(kEndOfMacros);
  return out;
}

// ---- Feature list: FINS files and INS2 blocks ----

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
  reader.take(version >= 224 ? 2 : 1);
  const int count = operators >= 1 && operators <= 4 ? int(operators) : 4;
  for (int i = 0; i < count; ++i) {
    if (reader.rest.size() < 8)
      return false;
    load_registers(patch, reader.take(8).first(7), 0x30 + i * 4, 16);
    Operator &op = patch.operators[static_cast<size_t>(i)];
    op.dt = detune_from_linear(op.dt);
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
    } else if (code == "MA") {
      read_macros(feature, patch.macros, kChannelMacros);
    } else if (code[0] == 'O' && code[1] >= '1' && code[1] <= '4') {
      read_macros(feature, patch.operator_macros[size_t(code[1] - '1')],
                  kOperatorMacros);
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

// ---- Instrument files before Furnace 127 ----

ParseResult read_old_instrument(const Source &in) {
  constexpr Field kOperator[] = {
      Field::AM,     Field::AR,       Field::DR,     Field::ML,
      Field::RR,     Field::SL,       Field::TL,     Field::Unused,
      Field::Unused, Field::LinearDT, Field::SR,     Field::SSG,
      Field::Unused, Field::Unused,   Field::Unused, Field::KS};
  constexpr size_t kOperatorSize = 32;

  if (in.data.size() < 24)
    return Error{"Not a legacy FUI format"};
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
  reader.u16(); // version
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
    if (!op.ssg_enable)
      op.ssg = 0;
  }
  return ParseOk{{patch}, {}};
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
  Bytes out = {'F', 'I', 'N', 'S', 0, 0, kFmOpn, 0};
  auto feature = [&](std::string_view code, const Bytes &data) {
    out.insert(out.end(), code.begin(), code.end());
    append(out, static_cast<uint32_t>(data.size()), 2);
    out.insert(out.end(), data.begin(), data.end());
  };

  // A feature holds at most 65535 bytes.
  const std::string name = patch.name.substr(0, 65534);
  Bytes data(name.begin(), name.end());
  data.push_back(0);
  feature("NA", data);

  data = {0xF4, // four operators, all enabled
          uint8_t(patch.algorithm << 4 | patch.feedback),
          uint8_t(patch.ams << 3 | patch.fms), 0};
  Patch linear = patch;
  for (Operator &op : linear.operators) {
    op.dt = detune_to_linear(op.dt);
    op.ssg = op.ssg_enable ? op.ssg : 0;
  }
  for (int i = 0; i < 4; ++i) {
    append_registers(data, linear, 7, 0x30 + i * 4, 16);
    data.push_back(0);
  }
  feature("FM", data);

  if (!patch.macros.empty())
    feature("MA", write_macros(patch.macros, kChannelMacros));
  for (size_t i = 0; i < 4; ++i)
    if (!patch.operator_macros[i].empty())
      feature("O" + std::to_string(i + 1),
              write_macros(patch.operator_macros[i], kOperatorMacros));
  feature("EN", {});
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
