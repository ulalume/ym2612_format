// What each format stores, checked through the converter: the bytes of one
// patch in every format, and what is no valid file.

#include "check.hpp"
#include "ym2612_format/detune.hpp"
#include "ym2612_format/ginpkg.hpp"

#include <miniz.h>

namespace {

/// Every parameter differs between the operators.
Patch sample() {
  Patch p;
  p.name = "name";
  p.ams = 2, p.fms = 3, p.algorithm = 5, p.feedback = 6;
  //                AR  DR  SR  RR  SL  TL   KS ML  DT SSG enabled AM
  p.operators = {{{31, 18, 7, 15, 2, 100, 3, 12, 7, 5, true, true},
                  {1, 2, 3, 4, 5, 6, 1, 7, 1, 0, false, false},
                  {20, 31, 30, 1, 14, 127, 2, 15, 3, 7, true, false},
                  {9, 10, 11, 12, 13, 14, 0, 1, 5, 0, true, true}}};
  return p;
}

enum Lost { kNothing = 0, kSensitivity = 1, kAm = 2, kSsg = 4 };

/// sample() without what a format does not store.
Patch sample_without(int lost) {
  Patch p = sample();
  if (lost & kSensitivity)
    p.ams = p.fms = 0;
  for (Operator &op : p.operators) {
    if (lost & kAm)
      op.am = false;
    if (lost & kSsg)
      op.ssg_enable = false, op.ssg = 0;
  }
  return p;
}

// ---- Binary formats ----

/// sample() in the formats whose files hold nothing else.
const struct {
  Format format;
  int lost;
  Bytes file;
} kFiles[] = {
    {Format::Eif, kSensitivity,
     hex("35 7C 17 3F 51 64 06 7F 0E DF 41 94 09 92 02 1F 8A"
         "   07 03 1E 0B 2F 54 E1 DC 0D 00 0F 08")},
    {Format::Spat, kSensitivity,
     hex("35 7C 17 3F 51 64 06 7F 0E DF 41 94 09 92 02 1F 8A"
         "   07 03 1E 0B 2F 54 E1 DC 0D 00 0F 08 00 00 00")},
    {Format::Tyi, kNothing,
     hex("7C 17 3F 51 64 06 7F 0E DF 41 94 09 92 02 1F 8A"
         " 07 03 1E 0B 2F 54 E1 DC 0D 00 0F 08 35 23 59 49")},
    {Format::Y12, kSensitivity,
     hex("7C 64 DF 92 07 2F 0D 00 00 00 00 00 00 00 00 00"
         " 17 06 41 02 03 54 00 00 00 00 00 00 00 00 00 00"
         " 3F 7F 94 1F 1E E1 0F 00 00 00 00 00 00 00 00 00"
         " 51 0E 09 8A 0B DC 08 00 00 00 00 00 00 00 00 00"
         " 05 06 00 00 00 00 00 00 00 00 00 00 00 00 00 00"
         " 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00"
         " 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00"
         " 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00")},
    {Format::Tfi, kSensitivity | kAm,
     hex("05 06 0C 00 64 03 1F 12 07 0F 02 0D 07 04 06 01 01 02 03 04 05 00"
         "      0F 06 7F 02 14 1F 1E 01 0E 0F 01 02 0E 00 09 0A 0B 0C 0D 08")},
    {Format::Vgi, kNothing,
     hex("05 06 23 0C 00 64 03 1F 92 07 0F 02 0D 07 04 06 01 01 02 03 04 05 00"
         "         0F 06 7F 02 14 1F 1E 01 0E 0F 01 02 0E 00 09 8A 0B 0C 0D "
         "08")},
    {Format::Dmp, kNothing,
     hex("0B 02 01 03 06 05 02"
         " 0C 64 1F 12 02 0F 01 03 00 07 0D 07 06 01 02 05 04 00 01 04 03 00"
         " 0F 7F 14 1F 0E 01 00 02 06 1E 0F 01 0E 09 0A 0D 0C 01 00 02 0B 08")},
    {Format::Fui, kNothing,
     hex("46 49 4E 53 B6 00 01 00 4E 41 05 00 6E 61 6D 65 00 46 4D 24 00"
         " F4 56 13 00 0C 64 DF 92 47 2F 0D 00 47 06 41 02 43 54 00 00"
         "             6F 7F 94 1F 5E E1 0F 00 21 0E 09 8A 4B DC 08 00"
         " 45 4E 00 00")},
    {Format::Ins, kSensitivity | kSsg,
     hex("4D 56 53 49 31 6E 61 6D 65 00 7C 17 3F 51 64 06 7F 0E DF 41 94 09"
         " 92 02 1F 8A 07 03 1E 0B 2F 54 E1 DC 35")},
    {Format::Dat, kNothing,
     hex("00 1E 30 7C 34 17 38 3F 3C 51 40 64 44 06 48 7F 4C 0E 50 DF 54 41"
         " 58 94 5C 09 60 92 64 02 68 1F 6C 8A 70 07 74 03 78 1E 7C 0B 80 2F"
         " 84 54 88 E1 8C DC 90 0D 94 00 98 0F 9C 08 B0 35 B4 23")},
};

Bytes file_of(Format format) {
  for (const auto &file : kFiles)
    if (file.format == format)
      return file.file;
  return {};
}

void binary_files() {
  for (const auto &[format, lost, file] : kFiles) {
    const Patch expected = sample_without(lost);
    CHECK(single(read(format, file)) == expected);
    // The content alone tells the format.
    CHECK(single(parse(file.data(), file.size(), std::nullopt, "name")) ==
          expected);
    if (format != Format::Ins && format != Format::Dat)
      CHECK(write(format, sample()) == file);
    for (int change : {-1, 1}) {
      Bytes resized = file;
      resized.resize(resized.size() + size_t(change));
      CHECK(format == Format::Fui || format == Format::Dmp ||
            !is_ok(read(format, resized)));
    }
  }
}

/// One changed byte that makes the file invalid.
void invalid_values() {
  const struct {
    Format format;
    size_t offset;
    uint8_t value;
  } cases[] = {
      {Format::Eif, 0, 0x40},  {Format::Eif, 1, 0x80},  // $B0, $30
      {Format::Eif, 5, 0x80},  {Format::Eif, 9, 0x20},  // $40, $50
      {Format::Eif, 13, 0x20}, {Format::Eif, 17, 0x20}, // $60, $70
      {Format::Eif, 25, 0x10},                          // $90
      {Format::Spat, 0, 0x40}, {Format::Spat, 31, 1},
      {Format::Tyi, 0, 0x80},  {Format::Tyi, 28, 0x40},
      {Format::Tyi, 31, 'J'},  {Format::Y12, 48, 0x80},
      {Format::Y12, 7, 1},     {Format::Y12, 64, 8},
      {Format::Y12, 65, 8},    {Format::Y12, 79, 1},
      {Format::Vgi, 0, 8},     {Format::Vgi, 1, 8},
      {Format::Vgi, 2, 0x08},  {Format::Vgi, 2, 0x40},
      {Format::Vgi, 3, 16},    {Format::Vgi, 4, 8},
      {Format::Vgi, 5, 128},   {Format::Vgi, 6, 4},
      {Format::Vgi, 7, 32},    {Format::Vgi, 8, 0x20},
      {Format::Vgi, 9, 32},    {Format::Vgi, 10, 16},
      {Format::Vgi, 11, 16},   {Format::Vgi, 12, 16},
      {Format::Dmp, 0, 12},    {Format::Dmp, 2, 0},
      {Format::Dmp, 3, 8},     {Format::Dmp, 4, 8},
      {Format::Dmp, 5, 8},     {Format::Dmp, 6, 4},
      {Format::Dmp, 7, 16},    {Format::Dmp, 8, 128},
      {Format::Dmp, 9, 32},    {Format::Dmp, 10, 32},
      {Format::Dmp, 11, 16},   {Format::Dmp, 12, 16},
      {Format::Dmp, 13, 2},    {Format::Dmp, 14, 4},
      {Format::Dmp, 15, 0x38}, {Format::Dmp, 16, 32},
      {Format::Dmp, 17, 16},   {Format::Fui, 6, 0}, // instrument type
      {Format::Fui, 17, 'X'},                       // no FM feature
      {Format::Fui, 19, 0xFF},                      // feature size
      {Format::Ins, 4, '2'},   {Format::Ins, 34, 0x40},
      {Format::Dat, 1, 29},    {Format::Dat, 3, 0x80},
      {Format::Dat, 4, 0x33},  {Format::Dat, 4, 0x30}, // address, order
      {Format::Dat, 58, 0xA0}, {Format::Dat, 58, 0xB1},
  };
  for (const auto &[format, offset, value] : cases) {
    Bytes file = file_of(format);
    file[offset] = value;
    const bool rejected = !is_ok(read(format, file));
    CHECK(rejected);
    if (!rejected)
      std::cerr << "  " << format_to_extension(format) << " " << offset << "\n";
  }
}

/// Bytes that are free: the ROM names of Y12, the speakers and the name of a
/// file without one.
void free_values() {
  Bytes y12 = file_of(Format::Y12);
  std::fill(y12.begin() + 80, y12.end(), 'x');
  CHECK(single(read(Format::Y12, y12)) == sample_without(kSensitivity));

  Bytes tyi = file_of(Format::Tyi);
  tyi[29] |= 0xC0;
  CHECK(single(read(Format::Tyi, tyi)) == sample());

  Bytes ins = file_of(Format::Ins);
  ins.erase(ins.begin() + 5, ins.begin() + 9);
  CHECK(single(read(Format::Ins, ins)).name == "name");

  // A list may leave out registers.
  Patch p = single(read(Format::Dat, hex("00 02 38 71 B0 2C")));
  Patch expected{.name = "name", .algorithm = 4, .feedback = 5};
  expected.operators[2].ml = 1, expected.operators[2].dt = 7;
  CHECK(p == expected);
  expected.operators[2] = {};
  CHECK(single(read(Format::Dat, hex("00 01 B0 2C"))) == expected);
  CHECK(!is_ok(read(Format::Dat, hex("01 01 B0 2C"))));
}

/// Files that are read only when their format is given.
void repaired_files() {
  auto repaired = [](Format format, const Bytes &file, const char *warning) {
    auto found = parse(file.data(), file.size(), std::nullopt, "name");
    CHECK(!is_ok(found));
    auto result = read(format, file);
    CHECK(is_ok(result) && get_ok(result).warnings.size() == 1 &&
          get_ok(result).warnings[0].find(warning) != std::string::npos);
    return single(result);
  };
  Bytes tfi = file_of(Format::Tfi);
  tfi[2] = 0x1C, tfi[6] = 0x3F;
  CHECK(repaired(Format::Tfi, tfi, "(OP1 MUL=28, OP1 AR=63)") ==
        sample_without(kSensitivity | kAm));

  Bytes dmp = file_of(Format::Dmp);
  dmp.resize(48);
  Patch expected = sample();
  expected.operators[3].sr = 0, expected.operators[3].dt = 7;
  expected.operators[3].ssg_enable = false;
  CHECK(repaired(Format::Dmp, dmp, "48 < 51") == expected);
}

void dmp_versions() {
  auto warnings = [](Bytes file) {
    auto result = read(Format::Dmp, file);
    CHECK(single(result) == sample());
    return is_ok(result) ? get_ok(result).warnings.size() : 99;
  };
  Bytes file = file_of(Format::Dmp);
  CHECK(warnings(file) == 0);
  // Version 9 has the instrument mode before the system.
  file[0] = 9, file[1] = 1, file[2] = 2;
  CHECK(warnings(file) == 0);
  file[0] = 10, file[1] = 2, file[2] = 1;
  CHECK(warnings(file) == 1);
  file[0] = 11, file[1] = 3;
  CHECK(warnings(file) == 1);
  // Version and system left out
  file = file_of(Format::Dmp);
  file.erase(file.begin(), file.begin() + 2);
  file[0] = file[1] = file[2] = 0;
  auto result = read(Format::Dmp, file);
  CHECK(single(result).feedback == 0 && get_ok(result).warnings.size() == 1);
}

void detune() {
  const int linear[] = {3, 4, 5, 6, 3, 2, 1, 0};
  for (int value = 0; value < 8; ++value) {
    CHECK(detune_to_linear(value) == linear[value]);
    CHECK(detune_from_linear(linear[value]) == (value == 4 ? 0 : value));
  }
}

// ---- DefleMask module ----

Bytes compressed(const Bytes &data) {
  mz_ulong size = mz_compressBound(data.size());
  Bytes out(size);
  CHECK(mz_compress(out.data(), &size, data.data(), data.size()) == MZ_OK);
  out.resize(size);
  return out;
}

void dmf() {
  // Per operator: AM AR DR ML RR SL TL DT2 KS DT SR SSG
  const Bytes operators = hex(
      "01 1F 12 0C 0F 02 64 00 03 00 07 0D 00 01 02 07 04 05 06 00 01 04 03 00"
      " 00 14 1F 0F 01 0E 7F 00 02 06 1E 0F 01 09 0A 01 0C 0D 0E 00 00 02 0B "
      "08");
  // The same before version 0x13, with parameters of other chips between
  const Bytes old_operators =
      hex("01 1F 00 12 00 00 00 0C 0F 02 00 64 00 00 03 00 07 0D"
          " 00 01 00 02 00 00 00 07 04 05 00 06 00 00 01 04 03 00"
          " 00 14 00 1F 00 00 00 0F 01 0E 00 7F 00 00 02 06 1E 0F"
          " 01 09 00 0A 00 00 00 01 0C 0D 00 0E 00 00 00 02 0B 08");
  for (int version : {0x12, 0x13, 0x18, 0x19, 0x1B}) {
    const bool old = version < 0x13;
    Bytes file = bytes(".DelekDefleMask.");
    append(file, {uint8_t(version), 2, 1, 'S', 1, 'A'});
    append(file, Bytes(10));                     // highlights, tempo
    append(file, Bytes(version < 0x18 ? 1 : 4)); // rows per pattern
    file.push_back(2);                           // rows of the matrix
    append(file, Bytes(version > 0x13 ? 0 : 1)); // arpeggio speed
    for (int i = 0; i < 10 * 2; ++i) {           // matrix
      file.push_back(0);
      if (version >= 0x19)
        append(file, i % 3 ? Bytes{0} : Bytes{2, 'A', 'B'}); // pattern name
    }
    file.push_back(3);         // instruments
    append(file, {1, 'P', 0}); // a PSG instrument with four macros
    append(file, {2, 1, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0});
    append(file, {4, 'n', 'a', 'm', 'e', 1});
    append(file, old ? hex("05 00 06 00 03 00 00 02") : hex("05 06 03 02"));
    append(file, old ? old_operators : operators);
    append(file, {0, 1});
    append(file, old ? hex("05 00 06 00 03 00 00 02") : hex("05 06 03 02"));
    append(file, old ? old_operators : operators);
    auto result = read(Format::Dmf, compressed(file));
    CHECK(is_ok(result) && get_ok(result).patches.size() == 2 &&
          get_ok(result).warnings.empty());
    if (!is_ok(result) || get_ok(result).patches.size() != 2)
      continue;
    Patch expected = sample();
    CHECK(get_ok(result).patches[0] == expected);
    expected.name = "name_2";
    CHECK(get_ok(result).patches[1] == expected);
  }

  // An unknown system: ten channels
  Bytes file = bytes(".DelekDefleMask.");
  append(file, {0x18, 0x7F, 0, 0});
  append(file, Bytes(10 + 4));
  append(file, {1}); // rows of the matrix
  append(file, Bytes(10));
  append(file, {1, 4, 'n', 'a', 'm', 'e', 1});
  append(file, hex("05 06 03 02"));
  append(file, operators);
  auto unknown = read(Format::Dmf, compressed(file));
  CHECK(single(unknown) == sample());
  CHECK(is_ok(unknown) && get_ok(unknown).warnings.size() == 1);

  CHECK(!is_ok(read(Format::Dmf, compressed(Bytes(100)))));
  CHECK(!is_ok(read(Format::Dmf, Bytes(100))));
}

// ---- Macros ----

template <size_t N> void fill(Macro *(&&macros)[N], int seed) {
  for (Macro *macro : macros) {
    // One, two and four bytes, with and without a sign
    const int32_t large[] = {200, -100, 30000, -30000, 2000000, -2000000};
    macro->values = {seed, large[seed % 6], 0};
    macro->type = static_cast<MacroType>(seed % 3);
    macro->loop = uint8_t(seed % 3);
    macro->release = uint8_t(seed);
    macro->speed = uint8_t(seed % 5);
    macro->delay = uint8_t(seed % 7);
    macro->mode = uint8_t(seed % 2);
    macro->instant_release = seed % 4 == 0;
    ++seed;
  }
}

Patch sample_with_macros() {
  Patch p = sample();
  ChannelMacros &m = p.macros;
  fill({&m.volume, &m.arpeggio, &m.duty, &m.wave, &m.pitch, &m.ex1, &m.ex2,
        &m.ex3, &m.algorithm, &m.feedback, &m.fms, &m.ams, &m.pan_left,
        &m.pan_right, &m.phase_reset, &m.ex4},
       1);
  int seed = 20;
  for (OperatorMacros &o : p.operator_macros)
    fill({&o.tl, &o.ar, &o.dr, &o.d2r, &o.rr, &o.sl, &o.dt, &o.ml, &o.rs,
          &o.ssg, &o.am},
         seed += 11);
  return p;
}

/// file_of(Format::Fui) with more features before the last one.
Bytes fui_with(const std::string &features) {
  Bytes file = file_of(Format::Fui);
  file.resize(file.size() - 4);
  append(file, hex(features + " 45 4E 00 00"));
  return file;
}

Bytes write_over(const Patch &patch, const Bytes &file) {
  auto result = serialize_over(Format::Fui, patch, file.data(), file.size());
  CHECK(is_ok(result));
  return is_ok(result) ? get_ok(result) : Bytes{};
}

/// The value of `patch` in a list of macros with one value each.
template <class Macros, size_t N>
void check_codes(const std::string &feature, Macros Patch::*macros,
                 Macro Macros::*const (&members)[N]) {
  for (size_t code = 0; code < N; ++code)
    if (members[code]) {
      Patch p = sample();
      (p.*macros.*members[code]).values = {5};
      const Bytes file = write(Format::Fui, p);
      // The size of the headers, then the code
      const size_t at = file.size() - 4 - 12;
      CHECK(Bytes(file.begin() + ptrdiff_t(at) - 4, file.end() - 4) ==
            hex(feature + " 0C 00 08 00 " + "0123456789AB"[code] +
                " 01 FF FF 00 01 00 01 05 FF"));
    }
}

void macros() {
  const Patch p = sample_with_macros();
  for (Format format : {Format::Fui, Format::Gin})
    CHECK(single(read(format, write(format, p))) == p);

  // Size of the headers; code, length, loop, release, mode, type, delay,
  // speed, values
  const std::string pitch = "04 02 01 FF 01 8D 02 03 FF FF 2C 01";
  const std::string am = "00 01 FF FF 00 01 00 01 01";
  const std::string all =
      "4D 41 0F 00 08 00 " + pitch + " FF 4F 32 0C 00 08 00 " + am + " FF";
  Patch one = sample();
  one.macros.pitch = {{-1, 300}, MacroType::LFO, 1, 255, 3, 2, 1, true};
  one.operator_macros[1].am.values = {1};
  CHECK(write(Format::Fui, one) == fui_with(all));
  CHECK(single(read(Format::Fui, fui_with(all))) == one);

  using C = ChannelMacros;
  check_codes<C, 12>("4D 41", &Patch::macros,
                     {&C::volume, &C::arpeggio, &C::duty, &C::wave, &C::pitch,
                      &C::ex1, &C::ex2, &C::ex3, &C::algorithm, &C::feedback,
                      &C::fms, &C::ams});

  // Longer headers, a macro that the YM2612 lacks, and no end mark
  CHECK(
      single(read(Format::Fui,
                  fui_with("4D 41 1B 00 0A 00 11 01 FF FF 00 01 00 01 00 00 05 "
                           "04 02 01 FF 01 8D 02 03 00 00 FF FF 2C 01"
                           " 4F 32 0C 00 08 00 " +
                           am + " FF"))) == one);

  // TL macros, and the range of ADSR and LFO ones, were volumes before 167.
  Bytes old = fui_with("4F 31 19 00 08 00 06 02 FF FF 00 01 00 01 7F 00"
                       " 06 03 FF FF 00 03 00 01 7F 00 05 FF");
  old[4] = 166;
  CHECK((single(read(Format::Fui, old)).operator_macros[0].tl.values ==
         std::vector<int32_t>{0, 127, 5}));
  Patch p166 = sample();
  p166.operator_macros[0].tl.values = {0, 127};
  old = file_of(Format::Fui);
  old[4] = 166;
  Bytes expected =
      fui_with("4F 31 0D 00 08 00 06 02 FF FF 00 01 00 01 7F 00 FF");
  expected[4] = 166;
  CHECK(write_over(p166, old) == expected);

  // From version 245 on, ADSR and LFO macros mean something else.
  Bytes later = fui_with(all);
  later[4] = 245;
  later.insert(later.begin() + 25, 0); // the block of the FM parameters
  later[19] = 0x25;
  Patch without = one;
  without.macros.pitch = {};
  CHECK(single(read(Format::Fui, later)) == without);
  CHECK(write_over(without, later) == later);
}

/// What a file holds beyond a patch stays when the patch is written over it.
void write_over_fui() {
  // Bits and features that the YM2612 lacks, macro 17 and wavetables
  Bytes file = file_of(Format::Fui);
  file[21] = 0x34;                                     // operators 3 and 4 off
  file[22] |= 0x88, file[23] |= 0xE0, file[24] = 0x25; // FMS2, preset
  file[25] |= 0x80, file[29] |= 0x80, file[31] = 0x50, file[32] = 0x7F;
  file.resize(file.size() - 4);
  const std::string unknown = "11 01 00 FF 00 01 00 01 09";
  const std::string volume = "00 02 FF 00 00 00 00 01 7F 40";
  append(file, hex("4D 41 16 00 08 00 " + unknown + " " + volume + " FF"));
  append(file, hex("58 58 03 00 01 02 03 57 4C 0B 00 02 00 01"));
  const size_t pointers = file.size();
  append(file, uint64_t(file.size() + 8 + 4), 4);
  append(file, 0, 4);
  append(file, hex("45 4E 00 00 57 41 56 45"));

  const Patch p = single(read(Format::Fui, file));
  CHECK(p.macros.volume.values == std::vector<int32_t>({127, 64}));
  CHECK(write_over(p, file) == file);

  Patch changed = p;
  changed.name = "longer";
  changed.operators[0].tl = 1;
  changed.operators[0].dt = 0;
  changed.macros.volume.values = {1};
  changed.macros.arpeggio.values = {12};
  Bytes expected = file;
  expected.erase(expected.begin() + 8, expected.begin() + 17);
  const Bytes name = hex("4E 41 07 00 6C 6F 6E 67 65 72 00");
  expected.insert(expected.begin() + 8, name.begin(), name.end());
  expected[27] = 0xBC, expected[28] = 0x01;
  const Bytes tail(expected.begin() + 59 + 4 + 22, expected.end());
  expected.resize(59);
  append(expected, hex("4D 41 1E 00 08 00 " + unknown +
                       " 00 01 FF 00 00 01 00 01 01"
                       " 01 01 FF FF 00 01 00 01 0C FF"));
  append(expected, tail);
  const uint32_t moved = uint32_t(expected.size() - 4);
  std::copy_n(reinterpret_cast<const uint8_t *>(&moved), 4,
              expected.end() - 16);
  CHECK(pointers + 2 + 8 == expected.size() - 16);
  CHECK(write_over(changed, file) == expected);
  CHECK(single(read(Format::Fui, expected)) == changed);

  // No macros are left.
  changed.macros = {};
  const Bytes none = write_over(changed, file);
  CHECK(single(read(Format::Fui, none)) == changed);

  // Without a name and an end; other formats and damaged files are written anew
  Bytes bare = file_of(Format::Fui);
  bare.erase(bare.begin() + 8, bare.begin() + 17);
  bare.resize(bare.size() - 4);
  CHECK(write_over(single(parse_as(Format::Fui, bare.data(), bare.size())),
                   bare) == bare);
  for (const Bytes &other : {Bytes{}, bytes("FINS"), file_of(Format::Eif)})
    CHECK(write_over(sample(), other) == file_of(Format::Fui));
  auto dmp = serialize_over(Format::Dmp, sample(), file.data(), file.size());
  CHECK(is_ok(dmp) && get_ok(dmp) == file_of(Format::Dmp));
}

// ---- GIN ----

std::string gin_text(const std::string &extra_operator = "",
                     const std::string &extra_channel = "",
                     const std::string &rest = "") {
  std::string operators;
  for (const Operator &op : sample().operators) {
    auto field = [&](const char *key, int value) {
      operators += "        \"" + std::string(key) +
                   "\": " + std::to_string(value) + ",\n";
    };
    operators += operators.empty() ? "" : ",\n";
    operators += "      {\n        \"amplitude_modulation_enable\": " +
                 std::string(op.am ? "true" : "false") + ",\n";
    field("attack_rate", op.ar);
    field("decay_rate", op.dr);
    field("detune", op.dt);
    field("key_scale", op.ks);
    field("multiple", op.ml);
    field("release_rate", op.rr);
    operators += extra_operator + "        \"ssg_enable\": " +
                 (op.ssg_enable ? "true" : "false") + ",\n";
    field("ssg_type_envelope_control", op.ssg);
    field("sustain_level", op.sl);
    field("sustain_rate", op.sr);
    operators +=
        "        \"total_level\": " + std::to_string(op.tl) + "\n      }";
  }
  return "{\n  \"channel\": {\n" + extra_channel +
         "    \"amplitude_modulation_sensitivity\": 2,\n"
         "    \"frequency_modulation_sensitivity\": 3\n  },\n"
         "  \"instrument\": {\n    \"algorithm\": 5,\n    \"feedback\": 6,\n"
         "    \"operators\": [\n" +
         operators + "\n    ]\n  },\n" + rest + "  \"name\": \"name\"\n}\n";
}

void gin() {
  CHECK(write(Format::Gin, sample()) == bytes(gin_text()));
  // Playback settings are left out when writing and ignored when reading.
  Patch playing = sample();
  playing.dac_enable = playing.lfo_enable = true;
  playing.left = playing.operators[0].enable = false;
  playing.lfo_frequency = 5;
  CHECK(write(Format::Gin, playing) == bytes(gin_text()));
  CHECK(single(read(
            Format::Gin,
            gin_text("\"enable\": false,\n", "\"left_speaker\": false,\n",
                     "\"device\": {\"dac_enable\": true, \"lfo_enable\": true,"
                     " \"lfo_frequency\": 5},\n"))) == sample());

  Patch with_macro = sample();
  with_macro.macros.volume.values = {1, -2};
  const std::string text = gin_text("", "",
                                    "  \"macros\": {\n    \"channel\": {\n"
                                    "      \"volume\": {\n"
                                    "        \"values\": [\n          1,\n"
                                    "          -2\n        ]\n      }\n"
                                    "    }\n  },\n");
  CHECK(write(Format::Gin, with_macro) == bytes(text));
  CHECK(single(read(Format::Gin, text)) == with_macro);
}

Bytes package(std::vector<std::pair<std::string, std::string>> entries) {
  mz_zip_archive archive{};
  CHECK(mz_zip_writer_init_heap(&archive, 0, 0));
  for (const auto &[name, content] : entries)
    CHECK(mz_zip_writer_add_mem(&archive, name.c_str(), content.data(),
                                content.size(), MZ_BEST_SPEED));
  void *data = nullptr;
  size_t size = 0;
  CHECK(mz_zip_writer_finalize_heap_archive(&archive, &data, &size));
  Bytes out(static_cast<uint8_t *>(data), static_cast<uint8_t *>(data) + size);
  mz_free(data);
  mz_zip_writer_end(&archive);
  return out;
}

void ginpkg() {
  CHECK(single(read(Format::Ginpkg, package({{"current.gin", gin_text()}})))
            .name == "name_current");
  CHECK(!is_ok(read(Format::Ginpkg, package({{"other.gin", gin_text()}}))));
  CHECK(!is_ok(read(Format::Ginpkg, package({{"current.gin", "{}"}}))));

  auto result = read(
      Format::Ginpkg,
      package({{"current.gin", gin_text()},
               {"a.gin", gin_text()},
               {"history.json",
                R"({"current": {"timestamp": "2024-01-02T03:04"}, "versions": [
                  {"uuid": "a", "timestamp": "10:20"},
                  {"uuid": "", "timestamp": "10:25"},
                  {"uuid": "c", "timestamp": ""},
                  {"uuid": "b", "timestamp": "10:30"}]})"}}));
  CHECK(is_ok(result) && get_ok(result).patches.size() == 2);
  if (is_ok(result) && get_ok(result).patches.size() == 2) {
    CHECK(get_ok(result).patches[0].name == "name_2024-01-02T03-04");
    CHECK(get_ok(result).patches[1].name == "name_10-20");
    CHECK(get_ok(result).warnings ==
          std::vector<std::string>{"Missing snapshot b.gin"});
  }
}

Ginpkg reread(const Bytes &data) {
  auto result = read_ginpkg(data.data(), data.size());
  CHECK(is_ok(result));
  return is_ok(result) ? get_ok(result) : Ginpkg{};
}

/// The uuid, timestamp, comment and patch name of each version.
std::string history(const Ginpkg &package) {
  std::string text;
  for (const auto &version : package.versions)
    text +=
        version.uuid.substr(0, 2) + "," + version.timestamp + "," +
        version.comment + "," +
        (version.gin.empty() ? ""
                             : single(read(Format::Gin, version.gin)).name) +
        " ";
  return text;
}

void ginpkg_history() {
  Ginpkg saved;
  for (const char *time : {"T1", "T2", "T3"}) {
    Patch patch = sample();
    patch.name = std::string("at ") + time;
    saved.save(patch, time);
  }
  saved.versions[1].comment = "second";
  auto written = write_ginpkg(saved);
  CHECK(is_ok(written));
  const Ginpkg back = reread(get_ok(written));
  CHECK(back.timestamp == "T3");
  CHECK(single(read(Format::Gin, back.gin)).name == "at T3");
  CHECK(back.versions.size() == 2);
  if (back.versions.size() != 2)
    return;
  const auto &uuid = back.versions[0].uuid;
  CHECK(uuid.size() == 32);
  CHECK(uuid.find_first_not_of("0123456789abcdef") == uuid.npos);
  CHECK(uuid != back.versions[1].uuid);
  CHECK(back.versions[0].timestamp == "T1" && back.versions[0].comment.empty());
  CHECK(back.versions[1].timestamp == "T2" &&
        back.versions[1].comment == "second");
  CHECK(single(read(Format::Gin, back.versions[0].gin)).name == "at T1");
  CHECK(read(Format::Ginpkg, get_ok(written)).index() == 0);

  // Versions without a place in the history, and a history that is damaged.
  const std::string a(32, 'a'), b(32, 'b');
  std::vector<std::pair<std::string, std::string>> files = {
      {"current.gin", gin_text()},
      {b + ".gin", gin_text()},
      {a + ".gin", gin_text()},
      {"__MACOSX/._current.gin", "none"},
      {"short.gin", "none"}};
  CHECK(history(reread(package(files))) == "bb,,,name aa,,,name ");
  auto with_history = [&](const std::string &text) {
    auto all = files;
    all.emplace_back("history.json", text);
    return history(reread(package(all)));
  };
  CHECK(with_history("{\"versions\": [{") == "bb,,,name aa,,,name ");
  CHECK(with_history("{\"versions\": 1}") == "bb,,,name aa,,,name ");
  CHECK(with_history("{\"versions\": [{\"uuid\": \"" + b +
                     "\", \"timestamp\": 1, \"comment\": \"c\"}, "
                     "{\"uuid\": \"dd\"}]}") == "aa,,,name bb,,c,name dd,,, ");

  // A patch without a time gets that of the save that makes it a version.
  Ginpkg untimed = reread(package({{"current.gin", gin_text()}}));
  untimed.save(sample(), "T9");
  CHECK(untimed.versions.size() == 1 && untimed.versions[0].timestamp == "T9");

  CHECK(!is_ok(read_ginpkg(nullptr, 0)));
  const Bytes text = bytes("not a zip");
  CHECK(!is_ok(read_ginpkg(text.data(), text.size())));
}

// ---- Text formats ----

const std::string kRows = "   31  18   7  15   2 100   3  12   7 113 ; OP1\n"
                          "   20  31  30   1  14 127   2  15   3  15 ; OP2\n"
                          "    1   2   3   4   5   6   1   7   1   0 ; OP3\n"
                          "    9  10  11  12  13  14   0   1   5 108 ; OP4\n";
const std::string kColumns = ";  AR  DR  SR  RR  SL  TL  KS  ML  DT SSG\n";

std::string mml_of(const Patch &patch) {
  auto text = serialize_text(Format::Mml, patch);
  CHECK(is_ok(text) && write(Format::Mml, patch) == bytes(get_ok(text)));
  return is_ok(text) ? get_ok(text) : "";
}

void mml() {
  Patch p = sample();
  const std::string head =
      "@1 fm ; name\n; ALG  FB\n    5   6\n" + kColumns + kRows;
  CHECK(mml_of(p) == head + "; 'lfo 2 3' ; LFO\n");
  CHECK(single(read(Format::Mml, mml_of(p))) == sample_without(kSensitivity));
  p.lfo_enable = true, p.lfo_frequency = 5, p.right = false;
  p.macros.pitch.values = {128};
  CHECK(mml_of(p) == head + "; 'lforate 6' 'lfo 2 3' ; LFO\n"
                            "; p2 ; Panning\n; @M1 1 ; pitch\n");
  p.left = false, p.right = true;
  CHECK(mml_of(p).find("; p1 ; Panning\n") != std::string::npos);
  p = sample_without(kSensitivity);
  p.name = "";
  CHECK(mml_of(p) ==
        "@1 fm ; Instrument\n; ALG  FB\n    5   6\n" + kColumns + kRows);

  // Values on the first line, commas, tabs, other definitions, no line break
  // at the end
  auto result = read(Format::Mml, "#title x\n@10 psg\n15 14\n@3\tFM 5,6\n" +
                                      kRows + "A @3 c\n@4 fm ; Two\r\n5 6\r\n" +
                                      kRows.substr(0, kRows.size() - 1));
  CHECK(is_ok(result) && get_ok(result).patches.size() == 2 &&
        get_ok(result).warnings.empty());
  if (is_ok(result) && get_ok(result).patches.size() == 2) {
    Patch expected = sample_without(kSensitivity);
    expected.name = "name_3";
    CHECK(get_ok(result).patches[0] == expected);
    expected.name = "Two";
    CHECK(get_ok(result).patches[1] == expected);
  }
  CHECK(!is_ok(read(Format::Mml, "A c d e\n")));

  Patch expected = sample_without(kSensitivity);
  expected.feedback = 0;
  CHECK(single(read(Format::Mml, "@1 fm 5 ; name\n" + kRows)) == expected);
}

/// The pitch macro as nodes of an @M definition; 128 is a semitone.
void mml_pitch() {
  const struct {
    std::vector<int32_t> values;
    int loop, speed;
    const char *nodes;
  } cases[] = {
      {{0}, 255, 1, "0"},
      {{64}, 255, 1, "0.5"},
      {{-13}, 255, 1, "-0.1"},
      {{-1}, 255, 1, "-0.01"},
      {{256, 256, 256}, 255, 1, "2:3"},
      {{0, 128, 256, 384}, 255, 1, "0>3:4"},
      {{0, 128, 256, 256, 256}, 255, 1, "0>2:3 2:2"},
      {{128}, 255, 4, "1:4"},
      {{0, 128}, 255, 3, "0>1:6"},
      {{0, 0, 128, 256}, 2, 1, "0:2 | 1>2:2"},
      {{0, 128, 256}, 1, 1, "0 | 1>2:2"},
      {{0, 128, 256}, 0, 1, "| 0>2:3"},
  };
  for (const auto &[values, loop, speed, nodes] : cases) {
    Patch p;
    p.macros.pitch.values = values;
    p.macros.pitch.loop = uint8_t(loop);
    p.macros.pitch.speed = uint8_t(speed);
    const std::string line = "; @M1 " + std::string(nodes) + " ; pitch\n";
    CHECK(mml_of(p).ends_with(line));
    // Neither steps to add up nor an LFO are pitches.
    p.macros.pitch.mode = 1;
    CHECK(!mml_of(p).ends_with(line));
    p.macros.pitch.mode = 0, p.macros.pitch.type = MacroType::LFO;
    CHECK(!mml_of(p).ends_with(line));
  }
}

void opm() {
  const std::string rows = "M1: 31 18 7 15 2 100 3 12 7 0 1\n"
                           "C1: 20 31 30 1 14 127 2 15 3 0 0\n"
                           "M2: 1 2 3 4 5 6 1 7 1 0 0 // comment\n"
                           "C2: 9 10 11 12 13 14 0 1 5 0 128\n";
  auto bank = [&](const std::string &lfo, const std::string &channel) {
    return "//MiOPMdrv sound bank Paramer Ver2002.04.22\n@:7 name\nLFO: " +
           lfo + "\nCH: " + channel + "\n" + rows;
  };
  Patch expected = sample_without(kSsg);
  expected.lfo_enable = true, expected.lfo_frequency = 6;
  auto result = read(Format::Opm, bank("200 1 1 0 0", "64 6 5 2 3 120 0"));
  CHECK(single(result) == expected);
  CHECK(get_ok(result).warnings.size() == 1);

  // Any of rate and depths turns the LFO on; each depth has its sensitivity.
  for (const char *lfo : {"1 0 0 0 0", "0 1 0 0 0", "0 0 1 0 0"}) {
    Patch p = single(read(Format::Opm, bank(lfo, "64 6 5 2 3 120 0")));
    CHECK(p.lfo_enable && p.lfo_frequency == 0);
    CHECK(p.ams == (lfo[2] == '1' ? 2 : 0) && p.fms == (lfo[4] == '1' ? 3 : 0));
  }

  // Without a depth the LFO does nothing, whatever the sensitivity.
  expected.ams = expected.fms = 0;
  CHECK(single(read(Format::Opm, bank("200 0 0 2 0", "64 6 5 2 3 120 0"))) ==
        expected);
  expected.lfo_enable = false, expected.lfo_frequency = 0;
  result = read(Format::Opm, bank("0 0 0 0 0", "64 6 5 2 3 120 0"));
  CHECK(single(result) == expected && get_ok(result).warnings.empty());

  // What the YM2612 lacks: slot mask, noise, second detune
  std::string text = bank("0 0 0 0 0", "64 6 5 0 0 8 1");
  text.replace(text.find("12 7 0"), 6, "12 7 2");
  result = read(Format::Opm, text + text.substr(text.find("@:")));
  CHECK(is_ok(result) && get_ok(result).patches.size() == 2 &&
        get_ok(result).warnings.size() == 3);

  // An instrument with too few operators and no name
  for (const char *missing : {"M2", "C2"}) {
    result = read(Format::Opm, "@:7 \nCH: 64 6 5 0 0 120 0\n" +
                                   rows.substr(0, rows.find(missing)));
    CHECK(single(result).name == "name_7" &&
          get_ok(result).warnings.size() == 1);
  }
  CHECK(!is_ok(read(Format::Opm, "@:7 x\n")));
}

void rym2612() {
  std::string xml = "<?xml version=\"1.0\"?>\n<RYM2612Params patchName=\"name\""
                    " category=\"Bass\">\n";
  auto param = [&](const std::string &id, double value) {
    xml += "  <PARAM id=\"" + id + "\" value=\"" + std::to_string(value) +
           "\"/>\n";
  };
  param("Algorithm", 6); // counted from 1
  param("Feedback", 6);
  param("AMS", 2);
  param("FMS", 3);
  param("LFO_Enable", 1);
  param("LFO_Speed", 4);
  const Patch p = sample();
  const int detune[] = {-3, 3, 1, -1};
  const size_t order[] = {0, 2, 1, 3};
  for (size_t i = 0; i < 4; ++i) {
    const Operator &op = p.operators[order[i]];
    const std::string prefix = "OP" + std::to_string(i + 1);
    param(prefix + "AR", op.ar);
    param(prefix + "D1R", op.dr);
    param(prefix + "D2R", op.sr);
    param(prefix + "RR", op.rr);
    param(prefix + "D2L", 15 - op.sl);
    param(prefix + "TL", 127 - op.tl - 2);
    param(prefix + "Vel", 2);
    param(prefix + "RS", op.ks);
    param(prefix + "MUL", op.ml * 1000);
    param(prefix + "DT", detune[i]);
    param(prefix + "SSGEG", op.ssg_enable ? op.ssg + 1 : 0);
    param(prefix + "AM", op.am);
  }
  Patch expected = p;
  expected.lfo_enable = true, expected.lfo_frequency = 4;
  CHECK(single(read(Format::Rym2612, xml + "</RYM2612Params>\n")) == expected);
  CHECK(!is_ok(read(Format::Rym2612, std::string("<xml/>"))));
}

// ---- Converter ----

void converter() {
  for (const FormatInfo &info : all_formats()) {
    CHECK(format_from_string(info.extension) == info.format);
    CHECK(format_to_extension(info.format) == info.extension);
    CHECK(info.can_read);
    CHECK(is_ok(serialize(info.format, sample())) == info.can_write);
    CHECK(is_ok(serialize_text(info.format, sample())) ==
          (info.format == Format::Mml));
    CHECK(!is_ok(parse_as(info.format, nullptr, 0)));
  }
  CHECK(format_from_string(".VGZ") == Format::Vgm);
  CHECK(!format_from_string("wav"));
  CHECK(!format_from_string(""));

  // A wrong hint does not matter, and its error is the one reported.
  const Bytes tfi = file_of(Format::Tfi);
  CHECK(is_ok(parse(tfi.data(), tfi.size(), Format::Vgm)));
  const Bytes junk(10, 0xFE);
  auto result = parse(junk.data(), junk.size(), Format::Eif);
  CHECK(!is_ok(result) &&
        get_error(result).message.starts_with("Not an EIF file"));
}

} // namespace

int main() {
  binary_files();
  invalid_values();
  free_values();
  repaired_files();
  dmp_versions();
  detune();
  dmf();
  macros();
  write_over_fui();
  gin();
  ginpkg();
  ginpkg_history();
  mml();
  mml_pitch();
  opm();
  rym2612();
  converter();
  return finish();
}
