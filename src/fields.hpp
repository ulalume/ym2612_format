// How formats store the parameters: as YM2612 register values, or with a byte
// or text column for each operator parameter.
#pragma once

#include "bytes.hpp"
#include "ym2612_format/patch.hpp"

namespace ym2612_format {

/// Limits every value to its range on the YM2612.
Patch in_range(Patch patch);

/// An integer from a text format; in_range() does the rest.
inline uint8_t to_byte(int value) {
  return static_cast<uint8_t>(std::clamp(value, 0, 255));
}

/// Text formats list the operators in signal order; Patch keeps them in
/// register order.
inline constexpr size_t kSignalOrder[4] = {0, 2, 1, 3};

// ---- Operator fields ----

/// The content of a byte or column.
enum class Field {
  // One parameter
  AR,
  DR,
  SR,
  RR,
  SL,
  TL,
  KS,
  ML,
  DT,       ///< As in the register: 0-3 for 0 to +3, 5-7 for -1 to -3
  LinearDT, ///< 0-6 for -3 to +3
  SSG,      ///< Waveform, plus 8 when enabled
  AM,
  // Two parameters, as in the registers
  DT_ML,
  KS_AR,
  AM_DR,
  SL_RR,
  Unused,
};

/// Bits that a valid value may have.
uint8_t field_bits(Field field);
uint8_t get_field(const Operator &op, Field field);
void set_field(Operator &op, Field field, uint8_t value);

/// Sets the fields from consecutive bytes; bits past their range are dropped.
void load_fields(Operator &op, std::span<const Field> fields, ByteView bytes);
void append_fields(Bytes &out, const Operator &op,
                   std::span<const Field> fields);

// ---- Registers $30-$9F, $B0 and $B4 ----

/// Sets `reg`, `reg` + `step`, ... from consecutive bytes. The registers of
/// the four operators are 4 apart, those of one operator 16. False when a byte
/// has bits that its register does not.
bool load_registers(Patch &patch, ByteView bytes, int reg, int step = 4);
void append_registers(Bytes &out, const Patch &patch, int count, int reg,
                      int step = 4);

/// Bits of a register that a patch uses.
uint8_t register_bits(int reg);

} // namespace ym2612_format
