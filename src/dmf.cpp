// DefleMask module: a zlib stream; only the FM instruments are read.
#include "fields.hpp"
#include "formats.hpp"

#include <cstdio>

namespace ym2612_format {

namespace {

constexpr Field kOperator[] = {Field::AM,       Field::AR,     Field::DR,
                               Field::ML,       Field::RR,     Field::SL,
                               Field::TL,       Field::Unused, Field::KS,
                               Field::LinearDT, Field::SR,     Field::SSG};
/// Before version 0x13 the parameters of other FM chips were stored too.
constexpr Field kOldOperator[] = {
    Field::AM,       Field::AR,     Field::Unused, Field::DR,     Field::Unused,
    Field::Unused,   Field::Unused, Field::ML,     Field::RR,     Field::SL,
    Field::Unused,   Field::TL,     Field::Unused, Field::Unused, Field::KS,
    Field::LinearDT, Field::SR,     Field::SSG};

/// Lower half of the system byte.
enum System {
  kGenesis = 2,
  kSms,
  kGameBoy,
  kPcEngine,
  kNes,
  kC64,
  kArcade,
  kNeoGeo
};

/// 0 for an unknown system.
size_t channel_count(uint8_t system) {
  const bool extended = system & 0x50; // extended channel 3 or 2
  switch (system & 0x0F) {
  case kGenesis: return extended ? 13 : 10;
  case kSms: return 4;
  case kGameBoy: return 4;
  case kPcEngine: return 6;
  case kNes: return 5;
  case kC64: return 3;
  case kArcade: return 13;
  case kNeoGeo: return extended ? 16 : 13;
  }
  return 0;
}

std::string hex(uint8_t value) {
  char text[5];
  std::snprintf(text, sizeof(text), "0x%02x", value);
  return text;
}

Patch read_fm(Reader &reader, bool old) {
  // Old files have a byte after the first three, and the operator count.
  auto value = [&](size_t unused) {
    uint8_t v = reader.u8();
    reader.take(old ? unused : 0);
    return v;
  };
  Patch patch;
  patch.algorithm = value(1) & 7;
  patch.feedback = value(1) & 7;
  patch.fms = value(2) & 7;
  patch.ams = value(0) & 3;
  std::span<const Field> fields = kOperator;
  if (old)
    fields = kOldOperator;
  for (Operator &op : patch.operators)
    load_fields(op, fields, reader.take(fields.size()));
  return patch;
}

void skip_standard(Reader &reader, uint8_t system) {
  auto macro = [&] {
    if (size_t length = reader.u8())
      reader.take(length * 4 + 1); // values and the loop position
  };
  const int base = system & 0x0F;
  if (base != kGameBoy)
    macro(); // volume
  macro();   // arpeggio
  reader.take(1);
  macro(); // duty
  macro(); // wavetable
  reader.take(base == kC64 ? 20 : base == kGameBoy ? 4 : 0);
}

} // namespace

ParseResult parse_dmf(const Source &in) {
  const Bytes data = inflate(in.data, Deflate::Zlib);
  if (data.empty())
    return Error{"Failed to decompress DMF data"};
  if (data.size() < 17)
    return Error{"DMF data too small"};
  if (!starts_with(data, ".DelekDefleMask."))
    return Error{"Not a DMF file (invalid magic)"};

  std::vector<std::string> warnings;
  Reader reader{ByteView(data).subspan(16)};
  const uint8_t version = reader.u8();
  if (version < 0x12 || version > 0x1B)
    warnings.push_back("Untested DMF version " + hex(version) +
                       ", attempting best-effort parse");
  const uint8_t system = reader.u8();
  size_t channels = channel_count(system);
  if (channels == 0) {
    warnings.push_back("Unknown system " + hex(system) +
                       ", guessing 10 channels");
    channels = 10;
  }

  reader.take(reader.u8()); // song name
  reader.take(reader.u8()); // author
  reader.take(2 + 8);       // highlights, time base, speed and refresh rate
  reader.take(version >= 0x18 ? 4 : 1); // rows per pattern
  const size_t rows = reader.u8();
  reader.take(version <= 0x13 ? 1 : 0); // arpeggio speed
  for (size_t i = 0; i < channels * rows; ++i) {
    reader.take(1); // pattern of the matrix
    if (version > 0x18)
      reader.take(reader.u8()); // its name
  }
  if (reader.rest.empty())
    return Error{"DMF truncated before instruments section"};

  std::vector<Patch> patches;
  const size_t count = reader.u8();
  for (size_t i = 0; i < count; ++i) {
    if (reader.rest.empty()) {
      warnings.push_back("DMF truncated at instrument " + std::to_string(i));
      break;
    }
    const std::string name = reader.string(reader.u8());
    if (reader.u8() != 1) {
      skip_standard(reader, system);
      continue;
    }
    patches.push_back(read_fm(reader, version < 0x13));
    patches.back().name =
        name.empty() ? numbered_name(in.name, "inst", std::to_string(i)) : name;
  }
  if (patches.empty())
    warnings.push_back("No FM instruments found in DMF file");
  return ParseOk{std::move(patches), std::move(warnings)};
}

} // namespace ym2612_format
