// Malformed files, values out of range, and values a format can barely hold.

#include "check.hpp"
#include "ym2612_format/detune.hpp"

#include <cstring>
#include <map>

namespace {

// ---- Furnace module ----

/// A module of the given version whose info block is `block` + `body`.
Bytes module(uint16_t version, const char *block, const Bytes &body) {
  Bytes m;
  append(m, bytes("-Furnace module-"));
  append(m, version, 2);
  append(m, 0, 2);
  append(m, 32, 4); // info block offset
  append(m, 0, 8);
  append(m, bytes(block));
  append(m, static_cast<uint32_t>(body.size()), 4);
  append(m, body);
  return m;
}

/// Version 240 info block up to an instrument list that claims `count`
/// entries and holds `pointers`.
Bytes inf2(uint32_t count, std::vector<uint32_t> pointers) {
  Bytes b(8 + 4 + 1 + 4 + 2 + 2 + 4 + 1, 0);
  b.push_back(4); // element type: instruments
  append(b, count, 4);
  for (uint32_t p : pointers)
    append(b, p, 4);
  return b;
}

/// Version 127-239 info block with one instrument pointer.
Bytes info(uint32_t pointer) {
  Bytes b(14, 0);
  append(b, 1, 2); // instruments
  b.resize(24 + 32 + 32 + 32 + 128 + 2 + 4 + 20, 0);
  append(b, pointer, 4);
  return b;
}

/// An INS2 block with a name and one FM feature.
Bytes ins2() {
  Bytes b;
  append(b, bytes("INS2"));
  append(b, 4 + 4 + 5 + 4 + 36, 4);
  append(b, 200, 2); // format version
  append(b, 1, 2);   // FM (OPN)
  append(b, bytes("NA"));
  append(b, 5, 2);
  append(b, bytes("Lead"));
  b.push_back(0);
  append(b, bytes("FM"));
  append(b, 36, 2);
  b.push_back(0xF4);
  b.push_back(0x25); // algorithm 2, feedback 5
  b.resize(b.size() + 34, 0);
  return b;
}

void module_offsets() {
  for (const char *magic : {"-Fur", "-Furnace module"})
    CHECK(!is_ok(read(Format::Fur, magic)));

  for (uint32_t pointer : {0xFFFFFFFFu, 0xFFFFFFF8u, 0x7FFFFFFFu}) {
    CHECK(!is_ok(read(Format::Fur, module(240, "INF2", inf2(1, {pointer})))));
    CHECK(!is_ok(read(Format::Fur, module(150, "INFO", info(pointer)))));
  }
  CHECK(!is_ok(read(Format::Fur, module(240, "INF2", inf2(0xFFFFFFFF, {})))));
  for (int distance : {-7, 0, 1}) { // from the end of the file to the info
    Bytes file = module(240, "INF2", inf2(0, {}));
    const uint32_t at = uint32_t(int(file.size()) + distance);
    std::memcpy(file.data() + 20, &at, 4);
    ParseResult result = read(Format::Fur, file);
    CHECK(!is_ok(result) &&
          get_error(result).message.find("out of range") != std::string::npos);
  }

  auto with_instrument = [](Bytes file, const Bytes &instrument) {
    uint32_t at = static_cast<uint32_t>(file.size());
    std::memcpy(file.data() + file.size() - 4, &at, 4);
    append(file, instrument);
    return file;
  };
  for (const Bytes &file :
       {with_instrument(module(240, "INF2", inf2(1, {0})), ins2()),
        with_instrument(module(150, "INFO", info(0)), ins2())}) {
    Patch p = single(read(Format::Fur, file));
    CHECK(p.name == "Lead" && p.algorithm == 2 && p.feedback == 5);
  }

  const Bytes oldest = with_instrument(module(127, "INFO", info(0)), ins2());
  CHECK(single(read(Format::Fur, oldest)).name == "Lead");
  CHECK(!is_ok(read(Format::Fur,
                    with_instrument(module(126, "INFO", info(0)), ins2()))));

  // Only four operators are read, whatever the count says.
  Bytes odd = ins2();
  odd[odd.size() - 36] = 0xF5;
  CHECK(single(read(Format::Fur,
                    with_instrument(module(240, "INF2", inf2(1, {0})), odd)))
            .feedback == 5);
}

// ---- Furnace instrument ----

void furnace_limits() {
  Patch p;
  p.name = std::string(70000, 'x');
  for (int i = 0; i < 300; ++i)
    p.macros.volume.values.push_back(i % 100);
  p.macros.pitch.values = {-2000000, 0, 2000000};
  Patch back = single(read(Format::Fui, write(Format::Fui, p)));
  CHECK(back.name == std::string(65534, 'x'));
  CHECK(back.macros.volume.values.size() == 255);
  CHECK(back.macros.volume.values.back() == 254 % 100);
  CHECK(back.macros.pitch.values == p.macros.pitch.values);

  for (std::vector<int32_t> values : {std::vector{-128, 127},
                                      {-129, 127},
                                      {-128, 128},
                                      {-32768, 32767},
                                      {-32769, 32767},
                                      {-32768, 32768}}) {
    p.macros.pitch.values = values;
    CHECK(
        single(read(Format::Fui, write(Format::Fui, p))).macros.pitch.values ==
        values);
  }

  auto size_with = [&](std::vector<int32_t> values) {
    p.macros.pitch.values = std::move(values);
    return write(Format::Fui, p).size();
  };
  CHECK(size_with({-32768, 32767}) == size_with({-129, 0}));
  CHECK(size_with({-32768, 32768}) == size_with({-129, 0}) + 4);

  // Both zeros of the detune
  for (uint8_t detune = 0; detune < 8; ++detune) {
    p.operators[0].dt = detune;
    CHECK(single(read(Format::Fui, write(Format::Fui, p))).operators[0].dt ==
          detune);
  }
}

/// Appends `count` numbers, all `other` but those given by index.
void column(Bytes &out, int count, int size, int other,
            const std::map<int, int> &values = {}) {
  for (int i = 0; i < count; ++i) {
    auto found = values.find(i);
    append(out, uint64_t(found == values.end() ? other : found->second), size);
  }
}

/// What follows the FM parameters in version 100.
Bytes legacy_macros() {
  Bytes b(4 + 24 + 16, 0);
  // Volume, arpeggio, duty, wave, pitch, extra 1-3
  column(b, 8, 4, 0, {{0, 3}, {1, 2}, {4, 1}}); // lengths
  column(b, 8, 4, -1, {{0, 1}});                // loops
  column(b, 4, 1, 0, {{0, 1}});                 // fixed arpeggio
  for (int value : {127, 60, 5, 48, 50, -100})
    append(b, uint64_t(value), 4);
  // Algorithm, feedback, FMS, AMS
  column(b, 4, 4, 0, {{0, 1}});
  column(b, 4, 4, -1);
  column(b, 12, 1, 0, {{8, 1}}); // types of both groups; bit 0 is no type
  append(b, 7, 4);
  // AM AR DR MULT RR SL TL DT2 RS DT D2R SSG of each operator
  const std::map<int, int> lengths[4] = {{{6, 2}}, {{1, 1}, {7, 1}}};
  for (const auto &length : lengths) {
    column(b, 12, 4, 0, length);
    column(b, 12, 4, -1);
    column(b, 12, 1, 0);
  }
  append(b, hex("7F 00 1E 03"));
  // Release points
  column(b, 12, 4, -1, {{0, 2}});
  column(b, 4 * 12, 4, -1, {{12 + 1, 0}});
  // DAM DVB EGT KSL SUS VIB WS KSR
  for (int i = 0; i < 4; ++i) {
    column(b, 8, 4, 0, {{2, i}});
    column(b, 2 * 8, 4, -1);
    column(b, 8, 1, 0);
  }
  append(b, hex("01 01 01 01 01 01"));
  b.resize(b.size() + 8 + 1 + 8, 0); // OPL drums, sample map, Namco 163
  // Left and right panning, phase reset, extra 4-8
  column(b, 8, 4, 0, {{0, 1}, {4, 1}});
  column(b, 2 * 8, 4, -1);
  column(b, 8, 1, 0);
  append(b, 2, 4);
  append(b, 9, 4);
  b.resize(b.size() + 44 + 2 + 17, 0); // FDS, OPZ, wavetable synthesizer
  column(b, 19, 1, 0, {{3, 1}});       // modes, without one for arpeggio
  b.resize(b.size() + 1 + 32, 0);      // C64, MultiPCM
  return b;
}

/// The format before version 127 of Furnace: one byte per parameter.
void legacy_furnace_instrument() {
  Bytes b;
  append(b, bytes("-Furnace instr.-"));
  append(b, 100, 2);
  append(b, 0, 2);
  append(b, 32, 4); // INST block offset
  append(b, 0, 8);
  append(b, bytes("INST"));
  append(b, 0, 4);
  append(b, 100, 2);
  b.push_back(1); // FM (OPN)
  b.push_back(0);
  append(b, bytes("Bell"));
  b.push_back(0);
  for (uint8_t v : {4, 3, 2, 1, 4, 0, 0, 0}) // ALG FB FMS AMS
    b.push_back(v);
  for (uint8_t ssg : {0, 8, 10, 15}) {
    // AM AR DR MULT RR SL TL DT2 RS DT D2R SSG
    for (uint8_t v : {1, 31, 5, 2, 7, 3, 20, 3, 2, 5, 9})
      b.push_back(v);
    b.push_back(ssg);
    for (uint8_t v : {1, 1, 1, 1}) // DAM DVB EGT KSL
      b.push_back(v);
    b.resize(b.size() + 16, 0);
  }
  Patch p = single(read(Format::Fui, b));
  CHECK(!p.has_macros());
  CHECK(p.name == "Bell" && p.algorithm == 4 && p.feedback == 3);
  CHECK(p.fms == 2 && p.ams == 1);
  Operator op{.ar = 31,
              .dr = 5,
              .sr = 9,
              .rr = 7,
              .sl = 3,
              .tl = 20,
              .ks = 2,
              .ml = 2,
              .dt = detune_from_linear(5),
              .am = true};
  CHECK(p.operators[0] == op);
  op.ssg_enable = true;
  CHECK(p.operators[1] == op);
  op.ssg = 2;
  CHECK(p.operators[2] == op);
  op.ssg = 7;
  CHECK(p.operators[3] == op);

  append(b, legacy_macros());
  Patch expected = p;
  expected.macros.volume.values = {127, 60, 5};
  expected.macros.volume.loop = 1;
  expected.macros.volume.release = 2;
  // Fixed notes, and back to the note that is played
  expected.macros.arpeggio.values = {48 + (1 << 30), 50 + (1 << 30), 0};
  expected.macros.pitch.values = {-100};
  expected.macros.pitch.mode = 1;
  expected.macros.algorithm.values = {7};
  expected.macros.pan_left.values = {2};
  expected.operator_macros[0].tl.values = {0, 127};
  expected.operator_macros[1].ar.values = {30};
  expected.operator_macros[1].ar.release = 0;
  CHECK(single(read(Format::Fui, b)) == expected);
  for (size_t size = 0; size < b.size(); size += 7)
    read(Format::Fui, Bytes(b.begin(), b.begin() + ptrdiff_t(size)));
}

// ---- JSON ----

std::string gin(const std::string &name, const std::string &value,
                const std::string &macros = "") {
  std::string op;
  for (const char *key :
       {"attack_rate", "decay_rate", "sustain_rate", "release_rate",
        "sustain_level", "total_level", "key_scale", "multiple", "detune",
        "ssg_type_envelope_control"})
    op += "\"" + std::string(key) + "\":" + value + ",";
  op = "{" + op + "\"ssg_enable\":true,\"amplitude_modulation_enable\":true}";
  return "{\"name\":\"" + name +
         "\",\"channel\":{\"amplitude_modulation_sensitivity\":" + value +
         ",\"frequency_modulation_sensitivity\":" + value +
         "},\"instrument\":{\"feedback\":" + value + ",\"algorithm\":" + value +
         ",\"operators\":[" + op + "," + op + "," + op + "," + op + "]}" +
         macros + "}";
}

Patch filled(bool high) {
  Patch p;
  if (high) {
    p.ams = 3, p.fms = 7, p.algorithm = 7, p.feedback = 7;
    for (auto &op : p.operators)
      op = {31, 31, 31, 15, 15, 127, 3, 15, 7, 7};
  }
  for (auto &op : p.operators)
    op.ssg_enable = op.am = true;
  return p;
}

void json_input() {
  for (const char *value : {"300", "1e300", "256", "31.5e4"}) {
    Patch p = single(read(Format::Gin, gin("", value)));
    p.name.clear();
    CHECK(p == filled(true));
  }
  for (const char *value : {"-1", "-1e300", "-256", "0"}) {
    Patch p = single(read(Format::Gin, gin("", value)));
    p.name.clear();
    CHECK(p == filled(false));
  }
  CHECK(!is_ok(read(Format::Gin, std::string(200000, '['))));
  CHECK(!is_ok(read(Format::Gin, gin("\\uZZZZ", "1"))));
  CHECK(single(read(Format::Gin, gin("\\ud83c\\udfb9 \\u30d4 \\u00e9", "1")))
            .name == "\xF0\x9F\x8E\xB9 \xE3\x83\x94 \xC3\xA9");
  CHECK(single(read(Format::Gin, gin("\\udbff\\udfff", "1"))).name ==
        "\xF4\x8F\xBF\xBF");
}

// ---- RYM2612 ----

void rym2612_ranges() {
  auto preset = [](const std::string &value) {
    std::string xml = "<x patchName=\"p\">";
    for (const char *id :
         {"Algorithm", "Feedback", "AMS", "FMS", "LFO_Speed", "OP1AR", "OP1D1R",
          "OP1D2R", "OP1RR", "OP1D2L", "OP1TL", "OP1RS", "OP1MUL"})
      xml += "<PARAM id=\"" + std::string(id) + "\" value=\"" + value + "\"/>";
    return xml + "</x>";
  };
  for (const char *value : {"999999", "nan", "-7", "1e30", "x"}) {
    Patch p = single(read(Format::Rym2612, preset(value)));
    const Operator &op = p.operators[0];
    CHECK(p.algorithm <= 7 && p.feedback <= 7 && p.ams <= 3 && p.fms <= 7);
    CHECK(p.lfo_frequency <= 7);
    CHECK(op.ar <= 31 && op.dr <= 31 && op.sr <= 31 && op.rr <= 15);
    CHECK(op.sl <= 15 && op.tl <= 127 && op.ks <= 3 && op.ml <= 15);
  }
}

// ---- Text ----

const std::string kRow = "31 0 0 7 0 20 0 1 3 0\n";

void mml() {
  Patch p;
  p.name = "a\r\n@2 fm ; b";
  p.macros.pitch.values = {INT32_MIN, INT32_MAX, 0};
  auto back = read(Format::Mml, write(Format::Mml, p));
  CHECK(single(back).name == "a  @2 fm ; b");

  auto result = read(Format::Mml, "@7 fm 1 2 ; short\n" + kRow + "@8 fm 1 2\n" +
                                      kRow + kRow + kRow + kRow);
  CHECK(single(result).name == "name_8");
  CHECK(is_ok(result) && get_ok(result).warnings.size() == 1 &&
        get_ok(result).warnings[0].find("@7 ") != std::string::npos);
}

void opm_panning() {
  for (const char *pan : {"0", "64", "128", "192"}) {
    std::string row = ": 31 0 0 7 0 20 0 1 3 0 0\n";
    Patch p =
        single(read(Format::Opm, "//MiOPMdrv\n@:0 x\nCH: " + std::string(pan) +
                                     " 5 4 0 0 120 0\nM1" + row + "C1" + row +
                                     "M2" + row + "C2" + row));
    CHECK(p.left && p.right);
  }
}

// ---- DMP ----

/// In an Arcade preset the detune byte holds DT2 in its high nibble.
void dmp_second_detune() {
  Bytes b = {0x0B, 0x08, 0x01, 0, 0, 0, 0};
  for (uint8_t dt : {0x00, 0x16, 0x24, 0x33})
    b.insert(b.end(), {1, 20, 31, 5, 2, 7, 0, 1, dt, 4, 0});
  Patch p = single(read(Format::Dmp, b));
  int expected[] = {0, 6, 4, 3};
  for (int i = 0; i < 4; ++i)
    CHECK(p.operators[i].dt == detune_from_linear(expected[i]));
}

// ---- Damaged files ----

/// Deflate data whose only code is one bit long: the other bit stands for
/// nothing, and the data has to end there.
void incomplete_deflate_code() {
  CHECK(!is_ok(read(Format::Dmf,
                    Bytes{0x78, 0x9C, 0x05, 0xC0, 0x81, 0x00, 0x00, 0x00, 0x00,
                          0x00, 0x90, 0xFF, 0x6B, 0xFE, 0xFF, 0xFF, 0xFF, 0xFF,
                          0xFF, 0xFF, 0xFF, 0x01, 0x00, 0x00, 0x00, 0x00})));
}

/// Every truncation and every changed byte of a small file of each writable
/// format; run under a sanitizer, this reads out of bounds nowhere.
void damaged_files() {
  Patch p = filled(true);
  p.name = "name";
  p.macros.pitch.values = {-300, 5, 70000};
  p.operator_macros[2].tl.values = {1, 2, 3};
  for (const auto &info : all_formats()) {
    if (!info.can_write)
      continue;
    const Bytes file = write(info.format, p);
    auto try_read = [&](const Bytes &data) {
      auto result = parse(data.data(), data.size(), info.format);
      if (is_ok(result))
        for (const auto &patch : get_ok(result).patches)
          CHECK(is_ok(serialize(Format::Mml, patch)));
    };
    for (size_t n = 1; n < file.size(); ++n)
      try_read(Bytes(file.begin(), file.begin() + static_cast<long>(n)));
    for (size_t i = 0; i < file.size(); ++i)
      for (int change : {0x01, 0x80, 0xFF}) {
        Bytes damaged = file;
        damaged[i] = static_cast<uint8_t>(damaged[i] ^ change);
        try_read(damaged);
      }
  }
}

} // namespace

int main() {
  module_offsets();
  furnace_limits();
  legacy_furnace_instrument();
  json_input();
  rym2612_ranges();
  mml();
  opm_panning();
  dmp_second_detune();
  incomplete_deflate_code();
  damaged_files();
  return finish();
}
