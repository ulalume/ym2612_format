// TFI (TFM Music Maker) and VGI (VGM Music Maker): algorithm, feedback, in VGI
// also $B4, then one byte per parameter for each operator.
#include "fields.hpp"
#include "formats.hpp"

namespace ym2612_format {

namespace {

constexpr Field kTfiOperator[] = {
    Field::ML, Field::LinearDT, Field::TL, Field::KS, Field::AR,
    Field::DR, Field::SR,       Field::RR, Field::SL, Field::SSG};
constexpr Field kVgiOperator[] = {
    Field::ML,    Field::LinearDT, Field::TL, Field::KS, Field::AR,
    Field::AM_DR, Field::SR,       Field::RR, Field::SL, Field::SSG};
constexpr const char *kNames[] = {"MUL", "DT", "TL", "RS", "AR",
                                  "DR",  "SR", "RR", "SL", "SSG-EG"};
constexpr size_t kFields = std::size(kNames);

/// Sets the patch and returns the values out of range, as "OP1 MUL=31, ...".
std::string load(Patch &patch, ByteView data, std::span<const Field> fields) {
  std::string invalid;
  auto check = [&](const std::string &name, uint8_t value, uint8_t bits) {
    if (value & ~bits)
      invalid +=
          (invalid.empty() ? "" : ", ") + name + "=" + std::to_string(value);
  };
  Reader reader{data};
  patch.algorithm = reader.u8();
  patch.feedback = reader.u8();
  check("ALG", patch.algorithm, 7);
  check("FB", patch.feedback, 7);
  patch.algorithm &= 7;
  patch.feedback &= 7;
  if (reader.rest.size() > 4 * kFields)
    load_registers(patch, reader.take(1), 0xB4);
  for (size_t op = 0; op < 4; ++op) {
    ByteView bytes = reader.take(kFields);
    load_fields(patch.operators[op], fields, bytes);
    for (size_t i = 0; i < kFields; ++i)
      check("OP" + std::to_string(op + 1) + " " + kNames[i], bytes[i],
            field_bits(fields[i]));
  }
  return invalid;
}

} // namespace

ParseResult parse_tfi(const Source &in) {
  // Without a signature, only the size and the ranges tell a TFI file.
  const Error error{"Not a TFI file (expected 42 bytes with valid ranges)"};
  if (in.data.size() != 2 + 4 * kFields)
    return error;
  Patch patch{.name = in.name};
  std::string invalid = load(patch, in.data, kTfiOperator);
  if (invalid.empty())
    return ParseOk{{patch}, {}};
  if (!in.chosen)
    return error;
  return ParseOk{
      {patch},
      {"TFI fields out of range (" + invalid + "), masked to hardware ranges"}};
}

ParseResult parse_vgi(const Source &in) {
  Patch patch{.name = in.name};
  if (in.data.size() != 3 + 4 * kFields ||
      (in.data[2] & ~register_bits(0xB4)) ||
      !load(patch, in.data, kVgiOperator).empty())
    return Error{"Not a VGI file (expected 43 bytes with valid ranges)"};
  return ParseOk{{patch}, {}};
}

Bytes write_tfi(const Patch &patch) {
  Bytes out = {patch.algorithm, patch.feedback};
  for (const Operator &op : patch.operators)
    append_fields(out, op, kTfiOperator);
  return out;
}

Bytes write_vgi(const Patch &patch) {
  Bytes out = {patch.algorithm, patch.feedback};
  append_registers(out, patch, 1, 0xB4);
  for (const Operator &op : patch.operators)
    append_fields(out, op, kVgiOperator);
  return out;
}

} // namespace ym2612_format
