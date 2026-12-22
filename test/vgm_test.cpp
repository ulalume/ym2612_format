// Instruments from VGM register logs.

#include "check.hpp"

#include <miniz.h>

namespace {

const Bytes kKeyOn = hex("52 28 F0");

/// Writes the test instrument to a channel; its carrier is the last operator.
Bytes instrument(int port, int channel) {
  Bytes out;
  auto write = [&](int reg, int value) {
    append(out, {uint8_t(0x52 + port), uint8_t(reg + channel), uint8_t(value)});
  };
  const uint8_t operators[4][7] = {{0x12, 0x28, 0x5F, 0x8A, 0x05, 0x28, 0x0C},
                                   {0x71, 0x00, 0x14, 0x00, 0x00, 0x06, 0x00},
                                   {0x04, 0x10, 0x99, 0x03, 0x02, 0x17, 0x00},
                                   {0x41, 0x08, 0x1C, 0x04, 0x01, 0x05, 0x00}};
  for (int op = 0; op < 4; ++op)
    for (int i = 0; i < 7; ++i)
      write(0x30 + i * 16 + op * 4, operators[op][i]);
  write(0xB0, 0x2A);
  write(0xB4, 0x92); // left speaker only
  return out;
}

Patch expected() {
  Patch p{.name = "name_0", .ams = 1, .fms = 2, .algorithm = 2, .feedback = 5};
  //                AR  DR  SR RR SL TL   KS ML DT SSG
  p.operators = {{{31, 10, 5, 8, 2, 0x28, 1, 2, 1, 4, true, true},
                  {20, 0, 0, 6, 0, 0, 0, 1, 7, 0},
                  {25, 3, 2, 7, 1, 16, 2, 4, 0, 0},
                  {28, 4, 1, 5, 0, 8, 0, 1, 4, 0}}};
  return p;
}

/// A version 1.50 file from the given commands.
Bytes vgm(const std::vector<Bytes> &commands) {
  Bytes file = bytes("Vgm ");
  file.resize(0x40);
  file[0x08] = 0x50, file[0x09] = 0x01;
  file[0x34] = 0x40 - 0x34; // data offset
  for (const Bytes &command : commands)
    append(file, command);
  file.push_back(0x66);
  return file;
}

ParseOk read_vgm(const std::vector<Bytes> &commands) {
  auto result = read(Format::Vgm, vgm(commands));
  CHECK(is_ok(result));
  return is_ok(result) ? get_ok(result) : ParseOk{};
}

void commands() {
  auto [patches, warnings] =
      read_vgm({instrument(0, 0),
                hex("50 9F  61 44 01  62  70  80  30 00  4F 00  90 00 02 00 2A"
                    " A0 00 00  C0 00 00 00  E0 00 00 00 00"),
                hex("67 66 00 04 00 00 00 52 28 F0 66"), // data block
                hex("67 66 00 04 00 00 80 52 28 F0 66"), // of the second chip
                hex("52 40 10"), instrument(0, 0),
                hex("52 A4 22 52 A0 69 52 AC 22 52 A8 69"), // frequencies
                kKeyOn});
  CHECK(patches == std::vector{expected()} && warnings.empty());

  const struct {
    int first, last, operands;
  } others[] = {{0x30, 0x3F, 1}, {0x40, 0x4E, 1},  {0x4F, 0x50, 1},
                {0x51, 0x5F, 2}, {0x61, 0x61, 2},  {0x62, 0x63, 0},
                {0x64, 0x64, 3}, {0x68, 0x68, 11}, {0x70, 0x8F, 0},
                {0x90, 0x91, 4}, {0x92, 0x92, 5},  {0x93, 0x93, 10},
                {0x94, 0x94, 1}, {0x95, 0x95, 4},  {0xA0, 0xBF, 2},
                {0xC0, 0xDF, 3}, {0xE0, 0xFF, 4}};
  for (const auto &[first, last, operands] : others)
    for (int command : {first, last}) {
      // Zero is no command, so the scan stops where it loses its place.
      Bytes other = {uint8_t(command)};
      other.resize(1 + size_t(operands));
      append(other, hex("61 00 00"));
      CHECK(read_vgm({instrument(0, 0), other, kKeyOn}).warnings.empty());
    }
  Bytes newer = vgm({instrument(0, 0), hex("40 00 00 4E 00 00"), kKeyOn});
  newer[0x08] = 0x61;
  CHECK(single(read(Format::Vgm, newer)) == expected());

  auto unknown = read_vgm({instrument(0, 0), kKeyOn, hex("00")});
  CHECK(unknown.patches.size() == 1 && unknown.warnings.size() == 1 &&
        unknown.warnings[0].find("0x00") != std::string::npos);
  for (const char *cut : {"68 66 00", "67 66 00 04 00", "67 66 00 04 00 00 00"})
    CHECK(read_vgm({instrument(0, 0), kKeyOn, hex(cut)}).warnings.size() == 1);
}

void grouping() {
  const Bytes quieter = hex("52 4C 30"), louder = hex("52 4C 02");
  const Bytes modulator = hex("52 40 50");
  auto patches = read_vgm({instrument(0, 0), kKeyOn, quieter, kKeyOn, louder,
                           kKeyOn, modulator, kKeyOn, kKeyOn})
                     .patches;
  Patch first = expected();
  first.operators[3].tl = 2;
  Patch second = first;
  second.name = "name_1", second.operators[0].tl = 0x50;
  CHECK((patches == std::vector{first, second}));

  // The same instrument on channel 4, and more quietly on channel 2
  patches =
      read_vgm({instrument(0, 0), kKeyOn, instrument(1, 0), hex("52 28 F4"),
                instrument(0, 1), hex("52 4D 30"), hex("52 28 F1")})
          .patches;
  CHECK(patches == std::vector{expected()});

  // Tremolo and vibrato settings do not make an instrument.
  patches =
      read_vgm({instrument(0, 0), kKeyOn, hex("52 B4 C0 52 60 0A"), kKeyOn})
          .patches;
  CHECK(patches == std::vector{expected()});
}

void silence() {
  auto nothing = read_vgm({hex("50 9F 62"), kKeyOn});
  CHECK(nothing.patches.empty() && nothing.warnings.size() == 1 &&
        nothing.warnings[0].find("no FM key-on") != std::string::npos);

  auto muted = read_vgm({instrument(0, 0), hex("52 4C 7F"), kKeyOn});
  CHECK(muted.patches.empty() && muted.warnings.size() == 1 &&
        muted.warnings[0].find("audible") != std::string::npos);

  auto without_attack =
      read_vgm({instrument(0, 0),
                hex("52 50 00 52 54 00 52 58 00 52 5C 00"), kKeyOn});
  CHECK(without_attack.patches.empty());

  // Channel codes 3 and 7 do not exist; channel 6 is silent under the DAC.
  const Bytes key_6 = hex("52 28 F6"), dac_on = hex("52 2B 80");
  const std::vector<Bytes> channel_6 = {instrument(1, 2), dac_on, key_6,
                                        hex("52 28 F3 52 28 F7 52 28 06")};
  CHECK(read_vgm(channel_6).patches.empty());
  auto audible = channel_6;
  append(audible.back(), hex("52 2B 00 52 28 F6"));
  CHECK(read_vgm(audible).patches == std::vector{expected()});
}

void lfo() {
  const Bytes on = hex("52 22 0B"), off = hex("52 22 03");
  Patch p = expected();
  p.lfo_enable = true, p.lfo_frequency = 3;
  for (const auto &log : std::vector<std::vector<Bytes>>{
           {on, instrument(0, 0), kKeyOn},
           {instrument(0, 0), kKeyOn, on, kKeyOn, off, kKeyOn}})
    CHECK(read_vgm(log).patches == std::vector{p});
}

void data_offset() {
  Bytes file = vgm({instrument(0, 0), kKeyOn});
  for (uint32_t offset : {0x04u, 0x7FFFFFFFu, 0xFFFFFFF0u}) {
    Bytes moved = file;
    for (int i = 0; i < 4; ++i)
      moved[0x34 + size_t(i)] = uint8_t(offset >> (8 * i));
    CHECK(!is_ok(read(Format::Vgm, moved)));
  }
  file[0x34] = 0; // the default, 0x40
  CHECK(single(read(Format::Vgm, file)) == expected());
}

void gzip() {
  const Bytes plain = vgm({instrument(0, 0), kKeyOn});
  auto packed = [&](uint8_t flags, const Bytes &fields) {
    Bytes out = {0x1F, 0x8B, 8, flags, 0, 0, 0, 0, 0, 255};
    append(out, fields);
    size_t size = 0;
    auto *data = static_cast<uint8_t *>(
        tdefl_compress_mem_to_heap(plain.data(), plain.size(), &size, 128));
    append(out, Bytes(data, data + size));
    mz_free(data);
    append(out, uint32_t(mz_crc32(MZ_CRC32_INIT, plain.data(), plain.size())),
           4);
    append(out, uint32_t(plain.size()), 4);
    return out;
  };
  // Extra field, file name, comment, header checksum
  const Bytes file = packed(0x1E, hex("02 00 41 42 61 00 62 00 12 34"));
  CHECK(single(read(Format::Vgm, file)) == expected());
  for (uint8_t flags : {0, 1}) // 1: the file is probably text
    CHECK(single(read(Format::Vgm, packed(flags, {}))) == expected());
  CHECK(single(read(Format::Vgm, packed(0x02, hex("12 34")))) == expected());

  auto damaged = [&](size_t offset, uint8_t change) {
    Bytes copy = file;
    copy[offset] ^= change;
    return !is_ok(read(Format::Vgm, copy));
  };
  CHECK(damaged(2, 1));                  // method
  CHECK(damaged(3, 0x20));               // reserved flag
  CHECK(damaged(file.size() / 2, 0xFF)); // data
  CHECK(damaged(file.size() - 8, 1));    // checksum
  CHECK(damaged(file.size() - 1, 0xFF)); // size
}

} // namespace

int main() {
  commands();
  grouping();
  silence();
  lfo();
  data_offset();
  gzip();
  return finish();
}
