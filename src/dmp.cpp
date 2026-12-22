// DefleMask preset: version, system, instrument mode, FMS, FB, ALG, AMS, then
// eleven bytes for each operator.
#include "fields.hpp"
#include "formats.hpp"

namespace ym2612_format {

namespace {

constexpr size_t kHeaderSize = 7;
constexpr Field kOperator[] = {Field::ML,       Field::TL, Field::AR, Field::DR,
                               Field::SL,       Field::RR, Field::AM, Field::KS,
                               Field::LinearDT, Field::SR, Field::SSG};
constexpr size_t kSize = kHeaderSize + 4 * std::size(kOperator);
constexpr uint8_t kVersion = 0x0B;
constexpr uint8_t kGenesis = 0x02;

} // namespace

ParseResult parse_dmp(const Source &in) {
  Bytes data(in.data.begin(), in.data.end());
  std::vector<std::string> warnings;

  if (data.size() == kSize - 2 && !data[0] && !data[1] && !data[2]) {
    data[0] = 1; // instrument mode FM
    data.insert(data.begin(), {kVersion, kGenesis});
    warnings.push_back("Heuristically repaired missing DMP header bytes");
  }
  if (data.size() < kHeaderSize)
    return Error{"DMP data too small to contain a header"};
  if (in.chosen && data.size() < kSize) {
    warnings.push_back("DMP data shorter than expected (" +
                       std::to_string(data.size()) + " < " +
                       std::to_string(kSize) + "), padding with zeros");
    data.resize(kSize);
  }

  // There is no signature, so everything the file says is checked.
  const uint8_t version = data[0];
  if (version > kVersion)
    return Error{"Unsupported DMP version " + std::to_string(version)};
  if (data.size() != kSize)
    return Error{"DMP size mismatch (expected " + std::to_string(kSize) +
                 " bytes for an FM preset, got " + std::to_string(data.size()) +
                 ")"};
  if (version == 9)
    std::swap(data[1], data[2]);
  else if (version != kVersion)
    warnings.push_back("Unrecognized DMP version " + std::to_string(version) +
                       ", attempting best-effort parse");
  const uint8_t system = data[1];
  if (data[2] != 1)
    return Error{"DMP instrument mode is not FM (" + std::to_string(data[2]) +
                 ")"};
  if (system != kGenesis && !(version <= 9 && system <= 1))
    warnings.push_back("Unsupported DMP system code: " +
                       std::to_string(system));

  Patch patch{.name = in.name,
              .ams = data[6],
              .fms = data[3],
              .algorithm = data[5],
              .feedback = data[4]};
  if (patch.fms > 7 || patch.feedback > 7 || patch.algorithm > 7 ||
      patch.ams > 3)
    return Error{"DMP header fields out of range"};

  Reader reader{ByteView(data).subspan(kHeaderSize)};
  for (Operator &op : patch.operators) {
    ByteView bytes = reader.take(std::size(kOperator));
    for (size_t i = 0; i < bytes.size(); ++i) {
      // Arcade presets keep DT2 (0-3) in the upper half of the detune byte.
      const bool detune = kOperator[i] == Field::LinearDT;
      if (bytes[i] > (detune ? 0x37 : field_bits(kOperator[i])))
        return Error{"DMP operator fields out of range"};
      set_field(op, kOperator[i], detune ? bytes[i] & 0x0F : bytes[i]);
    }
  }
  return ParseOk{{patch}, std::move(warnings)};
}

Bytes write_dmp(const Patch &patch) {
  Bytes out = {kVersion,       kGenesis,        1,        patch.fms,
               patch.feedback, patch.algorithm, patch.ams};
  for (const Operator &op : patch.operators)
    append_fields(out, op, kOperator);
  return out;
}

} // namespace ym2612_format
