// VGM and VGZ (gzip) register logs. An instrument is what the registers of a
// channel hold at a key-on; the states that differ only in volume count as one.
//
// The method (key-on snapshots, silent-state filter, grouping by carrier TL)
// is ported from vgm2pre - https://github.com/vgmtool/vgm2pre
// Copyright (c) 2013 Alex Rosario, MIT license - itself based on Shiru's
// VGM2TFI. This file is a reimplementation, not a verbatim copy.
#include "fields.hpp"
#include "formats.hpp"

#include <miniz.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <map>
#include <optional>

namespace ym2612_format {

namespace {

// ---- Channel state ----

/// $30, $34, ... $9C of a channel, then $B0 and $B4.
using Registers = std::array<uint8_t, 30>;
constexpr size_t kTl = 4, kAr = 8, kDr = 12, kAlgorithm = 28, kSensitivity = 29;
constexpr uint8_t kLfoOn = 0x08;

/// Place of a register of channel 1, or nothing for one that no patch holds.
std::optional<size_t> index_of(int reg) {
  if (reg >= 0x30 && reg < 0xA0)
    return static_cast<size_t>(reg - 0x30) / 4;
  if (reg == 0xB0)
    return kAlgorithm;
  if (reg == 0xB4)
    return kSensitivity;
  return std::nullopt;
}

bool is_carrier(const Registers &state, size_t op) {
  constexpr uint8_t masks[] = {0x8, 0x8, 0x8, 0x8, 0xC, 0xE, 0xE, 0xF};
  return masks[state[kAlgorithm] & 7] >> op & 1;
}

/// Whether any operator starts at a key-on.
bool has_attack(const Registers &state) {
  return std::any_of(state.begin() + kAr, state.begin() + kAr + 4,
                     [](uint8_t value) { return value & 0x1F; });
}

/// The state without the volume (carrier TL) and the vibrato and tremolo
/// settings, which change from note to note.
Registers identity(Registers state) {
  for (size_t op = 0; op < 4; ++op) {
    if (is_carrier(state, op))
      state[kTl + op] = 0;
    state[kDr + op] &= 0x1F;
  }
  state[kSensitivity] = 0;
  return state;
}

int loudness(const Registers &state) {
  int sum = 0;
  for (size_t op = 0; op < 4; ++op)
    if (is_carrier(state, op))
      sum += 127 - state[kTl + op];
  return sum;
}

// ---- Collecting ----

struct Snapshot {
  Registers state;
  uint8_t lfo; ///< Register $22 at the key-on
};

class Collector {
public:
  void write(int port, uint8_t reg, uint8_t value) {
    if (port == 0 && reg == 0x22)
      lfo_ = value & 0x0F;
    else if (port == 0 && reg == 0x28)
      key_on(value);
    else if (port == 0 && reg == 0x2B)
      dac_on_ = value & 0x80;
    else if (auto index = index_of(reg & ~3); index && reg % 4 != 3)
      channels_[size_t(port * 3 + reg % 4)][*index] =
          value & register_bits(reg & ~3);
  }

  bool heard_any() const { return !snapshots_.empty(); }

  /// The loudest state of each instrument, in the order of appearance, without
  /// those that have no level.
  std::vector<Snapshot> loudest() const {
    std::vector<Snapshot> best;
    std::map<Registers, size_t> instruments; // place in `best`
    for (const Snapshot &snapshot : snapshots_) {
      auto [found, added] =
          instruments.try_emplace(identity(snapshot.state), best.size());
      if (added)
        best.push_back(snapshot);
      else if (loudness(snapshot.state) > loudness(best[found->second].state))
        best[found->second] = snapshot;
    }
    std::erase_if(best, [](const Snapshot &s) { return !loudness(s.state); });
    return best;
  }

private:
  void key_on(uint8_t value) {
    const int channel = value & 7; // 0-2 and 4-6
    if (channel % 4 == 3 || !(value & 0xF0) || (channel == 6 && dac_on_))
      return;
    const Registers &state = channels_[size_t(channel - channel / 4)];
    if (!has_attack(state))
      return;
    auto [found, added] = seen_.try_emplace(state, snapshots_.size());
    if (added)
      snapshots_.push_back({state, lfo_});
    else if (uint8_t &lfo = snapshots_[found->second].lfo;
             (lfo_ & kLfoOn) && !(lfo & kLfoOn))
      lfo = lfo_; // the same state again, now with the LFO
  }

  std::array<Registers, 6> channels_{};
  bool dac_on_ = false;
  uint8_t lfo_ = 0;
  std::vector<Snapshot> snapshots_;
  std::map<Registers, size_t> seen_; ///< Place in snapshots_
};

Patch to_patch(const Snapshot &snapshot) {
  Patch patch;
  load_registers(patch, ByteView(snapshot.state).first(kAlgorithm), 0x30);
  load_registers(patch, ByteView(snapshot.state).subspan(kAlgorithm), 0xB0);
  patch.lfo_enable = snapshot.lfo & kLfoOn;
  patch.lfo_frequency = snapshot.lfo & 7;
  return patch;
}

// ---- File ----

bool is_gzip(ByteView data) { return starts_with(data, "\x1F\x8B"); }

/// Empty when the data is damaged.
Bytes gunzip(ByteView file) {
  if (file.size() < 18 || file[2] != 8 || (file[3] & 0xE0))
    return {};
  const uint8_t flags = file[3];
  Reader reader{file.subspan(10, file.size() - 18)};
  Reader trailer{file.last(8)};
  if (flags & 0x04)
    reader.take(reader.u16()); // extra field
  if (flags & 0x08)
    reader.c_string(); // file name
  if (flags & 0x10)
    reader.c_string(); // comment
  if (flags & 0x02)
    reader.u16(); // header checksum
  Bytes data = inflate(reader.rest, Deflate::Raw);
  const uint32_t checksum = trailer.u32();
  if (data.size() != trailer.u32() ||
      mz_crc32(MZ_CRC32_INIT, data.data(), data.size()) != checksum)
    return {};
  return data;
}

/// Operand bytes of a command; -1 for an unknown one.
int operand_length(uint8_t command, uint32_t version) {
  struct Range {
    uint8_t first, last;
    int8_t length;
  };
  // 0x66 (end) and 0x67 (data block) are handled by the caller.
  constexpr Range ranges[] = {
      {0x30, 0x3F, 1}, {0x40, 0x4E, 2}, {0x4F, 0x50, 1}, {0x51, 0x5F, 2},
      {0x61, 0x61, 2}, {0x62, 0x63, 0}, {0x64, 0x64, 3}, {0x68, 0x68, 11},
      {0x70, 0x8F, 0}, {0x90, 0x91, 4}, {0x92, 0x92, 5}, {0x93, 0x93, 10},
      {0x94, 0x94, 1}, {0x95, 0x95, 4}, {0xA0, 0xBF, 2}, {0xC0, 0xDF, 3},
      {0xE0, 0xFF, 4}};
  if (command >= 0x40 && command <= 0x4E && version < 0x161)
    return 1;
  for (const Range &range : ranges)
    if (command >= range.first && command <= range.last)
      return range.length;
  return -1;
}

/// Feeds the YM2612 writes to `collector`; the result is a warning or empty.
std::string scan(Reader reader, uint32_t version, Collector &collector) {
  while (!reader.rest.empty()) {
    const uint8_t command = reader.u8();
    if (command == 0x66)
      break;
    if (command == 0x67) { // 0x66, type, size, data
      if (reader.rest.size() < 6)
        return "VGM data truncated mid-command";
      reader.take(2);
      const uint32_t size = reader.u32() & 0x7FFFFFFF; // bit 31: second chip
      if (reader.take(size).size() < size)
        return "VGM data block runs past end of file";
      continue;
    }
    const int length = operand_length(command, version);
    if (length < 0) {
      char text[3];
      std::snprintf(text, sizeof(text), "%02X", command);
      return std::string("Unknown VGM command 0x") + text + "; stopping scan";
    }
    ByteView operands = reader.take(size_t(length));
    if (operands.size() < size_t(length))
      return "VGM data truncated mid-command";
    if (command == 0x52 || command == 0x53)
      collector.write(command - 0x52, operands[0], operands[1]);
  }
  return {};
}

} // namespace

ParseResult parse_vgm(const Source &in) {
  Bytes inflated;
  ByteView file = in.data;
  if (is_gzip(file)) {
    inflated = gunzip(file);
    if (inflated.empty())
      return Error{"Failed to decompress VGZ (gzip) data"};
    file = inflated;
  }
  constexpr size_t kHeaderSize = 0x40, kDataOffset = 0x34;
  if (file.size() < kHeaderSize || !starts_with(file, "Vgm "))
    return Error{"Not a VGM file (missing 'Vgm ' magic)"};
  const uint32_t version = Reader{file.subspan(8)}.u32();
  uint64_t start = kHeaderSize;
  if (const uint32_t offset = Reader{file.subspan(kDataOffset)}.u32();
      version >= 0x150 && offset)
    start = uint64_t{kDataOffset} + offset;
  if (start < kHeaderSize || start >= file.size())
    return Error{"VGM data offset out of bounds"};

  Collector collector;
  std::vector<std::string> warnings;
  if (auto warning =
          scan(Reader{file.subspan(size_t(start))}, version, collector);
      !warning.empty())
    warnings.push_back(warning);

  std::vector<Patch> patches;
  for (const Snapshot &snapshot : collector.loudest()) {
    patches.push_back(to_patch(snapshot));
    patches.back().name =
        numbered_name(in.name, "vgm", std::to_string(patches.size() - 1));
  }
  if (patches.empty())
    warnings.push_back(
        collector.heard_any()
            ? "No audible YM2612 instruments found (every captured state has "
              "all carrier operators muted)"
            : "No YM2612 instruments found (no FM key-on events)");
  return ParseOk{std::move(patches), std::move(warnings)};
}

} // namespace ym2612_format
