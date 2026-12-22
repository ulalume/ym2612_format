// Formats that store YM2612 register values: EIF, SPAT, TYI, Y12, INS, DAT.
#include "fields.hpp"
#include "formats.hpp"

namespace ym2612_format {

namespace {

/// Registers $30-$9F of the four operators; $90 (SSG-EG) comes last.
constexpr int kOperatorBytes = 7 * 4;

bool all_zero(ByteView bytes) {
  return std::all_of(bytes.begin(), bytes.end(), [](uint8_t b) { return !b; });
}

} // namespace

// ---- EIF (Echo): $B0, $30-$9F ----

constexpr size_t kEifSize = 1 + kOperatorBytes;

static bool load_eif(Patch &patch, ByteView data) {
  return data.size() == kEifSize &&
         load_registers(patch, data.first(1), 0xB0) &&
         load_registers(patch, data.subspan(1), 0x30);
}

ParseResult parse_eif(const Source &in) {
  Patch patch{.name = in.name};
  if (!load_eif(patch, in.data))
    return Error{"Not an EIF file (expected 29 bytes with valid ranges)"};
  return ParseOk{{patch}, {}};
}

Bytes write_eif(const Patch &patch) {
  Bytes out;
  append_registers(out, patch, 1, 0xB0);
  append_registers(out, patch, kOperatorBytes, 0x30);
  return out;
}

// ---- SPAT (Sona): EIF and three zero bytes ----

ParseResult parse_spat(const Source &in) {
  if (in.data.size() != 32)
    return Error{"Not a SonaPatch file (expected 32 bytes)"};
  if (!all_zero(in.data.subspan(kEifSize)))
    return Error{"Not a SonaPatch file (reserved bytes must be 0)"};
  Patch patch{.name = in.name};
  if (!load_eif(patch, in.data.first(kEifSize)))
    return Error{"Not a SonaPatch file (invalid register ranges)"};
  return ParseOk{{patch}, {}};
}

Bytes write_spat(const Patch &patch) {
  Bytes out = write_eif(patch);
  out.resize(32);
  return out;
}

// ---- TYI: $30-$9F, $B0, $B4, "YI" ----

ParseResult parse_tyi(const Source &in) {
  if (in.data.size() != 32)
    return Error{"Not a TYI file (expected 32 bytes)"};
  if (!starts_with(in.data.subspan(30), "YI"))
    return Error{"Not a TYI file (missing YI signature)"};
  Patch patch{.name = in.name};
  if (!load_registers(patch, in.data.first(kOperatorBytes), 0x30) ||
      !load_registers(patch, in.data.subspan(kOperatorBytes, 2), 0xB0))
    return Error{"Not a TYI file (invalid register ranges)"};
  return ParseOk{{patch}, {}};
}

Bytes write_tyi(const Patch &patch) {
  Bytes out;
  append_registers(out, patch, kOperatorBytes, 0x30);
  append_registers(out, patch, 2, 0xB0);
  out.insert(out.end(), {'Y', 'I'});
  return out;
}

// ---- Y12 (Gens KMod) ----
// Four 16-byte blocks: $30, $40, ... $90 of an operator and zeros. Then one
// byte each for algorithm and feedback, 14 zeros, and three 16-byte names of
// the ROM.

ParseResult parse_y12(const Source &in) {
  if (in.data.size() != 128)
    return Error{"Not a Y12 file (expected 128 bytes)"};
  Patch patch{.name = in.name};
  bool valid = true;
  for (int op = 0; op < 4; ++op) {
    ByteView block = in.data.subspan(static_cast<size_t>(op) * 16, 16);
    valid = valid && load_registers(patch, block.first(7), 0x30 + op * 4, 16) &&
            all_zero(block.subspan(7));
  }
  patch.algorithm = in.data[64];
  patch.feedback = in.data[65];
  if (!valid || patch.algorithm > 7 || patch.feedback > 7 ||
      !all_zero(in.data.subspan(66, 14)))
    return Error{"Not a Y12 file (invalid register ranges)"};
  return ParseOk{{patch}, {}};
}

Bytes write_y12(const Patch &patch) {
  Bytes out;
  for (int op = 0; op < 4; ++op) {
    append_registers(out, patch, 7, 0x30 + op * 4, 16);
    out.resize(out.size() + 9);
  }
  out.insert(out.end(), {patch.algorithm, patch.feedback});
  out.resize(128);
  return out;
}

// ---- INS (MVS Tracker MD): "MVSI1", name, NUL, $30-$8F, $B0 ----

ParseResult parse_ins(const Source &in) {
  constexpr size_t kOperators = kOperatorBytes - 4; // no SSG-EG
  if (in.data.size() < 5 + 1 + kOperators + 1)
    return Error{"Not an INS file (too small)"};
  if (!starts_with(in.data, "MVSI1"))
    return Error{"Not an INS file (missing MVSI1 signature)"};
  Reader reader{in.data.subspan(5)};
  if (std::find(reader.rest.begin(), reader.rest.end(), 0) == reader.rest.end())
    return Error{"Not an INS file (unterminated name)"};
  Patch patch{.name = reader.c_string()};
  if (patch.name.empty())
    patch.name = in.name;
  if (reader.rest.size() != kOperators + 1)
    return Error{"Not an INS file (expected 25 bytes of patch data)"};
  if (!load_registers(patch, reader.take(kOperators), 0x30) ||
      !load_registers(patch, reader.rest, 0xB0))
    return Error{"Not an INS file (invalid register ranges)"};
  return ParseOk{{patch}, {}};
}

// ---- DAT (YM2612 Instrument Editor) ----
// A big-endian count and that many pairs of register address and value. The
// addresses ascend, and $B0 is always among them.

ParseResult parse_dat(const Source &in) {
  if (in.data.size() < 4)
    return Error{"Not a DAT file (too small)"};
  const size_t count = static_cast<size_t>(in.data[0] << 8 | in.data[1]);
  if (count == 0 || in.data.size() != 2 + count * 2)
    return Error{"Not a DAT file (size does not match pair count)"};

  Patch patch{.name = in.name};
  bool valid = true, has_algorithm = false;
  int previous = 0;
  for (size_t i = 2; i < in.data.size(); i += 2) {
    const int reg = in.data[i];
    const bool known = (reg >= 0x30 && reg < 0xA0 && reg % 4 == 0) ||
                       reg == 0xB0 || reg == 0xB4;
    valid = valid && known && reg > previous &&
            load_registers(patch, in.data.subspan(i + 1, 1), reg);
    has_algorithm = has_algorithm || reg == 0xB0;
    previous = reg;
  }
  if (!valid || !has_algorithm)
    return Error{"Not a DAT file (invalid register list)"};
  return ParseOk{{patch}, {}};
}

} // namespace ym2612_format
