#include "fields.hpp"

#include "ym2612_format/detune.hpp"

namespace ym2612_format {

Patch in_range(Patch patch) {
  auto limit = [](uint8_t &value, uint8_t max) {
    value = std::min(value, max);
  };
  limit(patch.lfo_frequency, 7);
  limit(patch.ams, 3);
  limit(patch.fms, 7);
  limit(patch.algorithm, 7);
  limit(patch.feedback, 7);
  for (Operator &op : patch.operators) {
    limit(op.ar, 31);
    limit(op.dr, 31);
    limit(op.sr, 31);
    limit(op.rr, 15);
    limit(op.sl, 15);
    limit(op.tl, 127);
    limit(op.ks, 3);
    limit(op.ml, 15);
    limit(op.dt, 7);
    limit(op.ssg, 7);
  }
  return patch;
}

// ---- Operator fields ----

uint8_t field_bits(Field field) {
  switch (field) {
  case Field::AR:
  case Field::DR:
  case Field::SR: return 0x1F;
  case Field::RR:
  case Field::SL:
  case Field::ML:
  case Field::SSG: return 0x0F;
  case Field::TL:
  case Field::DT_ML: return 0x7F;
  case Field::DT:
  case Field::LinearDT: return 0x07;
  case Field::KS: return 0x03;
  case Field::AM: return 0x01;
  case Field::KS_AR: return 0xDF;
  case Field::AM_DR: return 0x9F;
  case Field::SL_RR:
  case Field::Unused: break;
  }
  return 0xFF;
}

uint8_t get_field(const Operator &op, Field field) {
  auto pack = [](int high, int shift, int low) {
    return static_cast<uint8_t>(high << shift | low);
  };
  switch (field) {
  case Field::AR: return op.ar;
  case Field::DR: return op.dr;
  case Field::SR: return op.sr;
  case Field::RR: return op.rr;
  case Field::SL: return op.sl;
  case Field::TL: return op.tl;
  case Field::KS: return op.ks;
  case Field::ML: return op.ml;
  case Field::DT: return op.dt;
  case Field::LinearDT: return detune_to_linear(op.dt);
  case Field::SSG: return pack(op.ssg_enable, 3, op.ssg);
  case Field::AM: return op.am;
  case Field::DT_ML: return pack(op.dt, 4, op.ml);
  case Field::KS_AR: return pack(op.ks, 6, op.ar);
  case Field::AM_DR: return pack(op.am, 7, op.dr);
  case Field::SL_RR: return pack(op.sl, 4, op.rr);
  case Field::Unused: break;
  }
  return 0;
}

void set_field(Operator &op, Field field, uint8_t value) {
  switch (field) {
  case Field::AR: op.ar = value; break;
  case Field::DR: op.dr = value; break;
  case Field::SR: op.sr = value; break;
  case Field::RR: op.rr = value; break;
  case Field::SL: op.sl = value; break;
  case Field::TL: op.tl = value; break;
  case Field::KS: op.ks = value; break;
  case Field::ML: op.ml = value; break;
  case Field::DT: op.dt = value; break;
  case Field::LinearDT: op.dt = detune_from_linear(value); break;
  case Field::SSG: op.ssg_enable = value & 0x08, op.ssg = value & 0x07; break;
  case Field::AM: op.am = value; break;
  case Field::DT_ML: op.dt = value >> 4, op.ml = value & 0x0F; break;
  case Field::KS_AR: op.ks = value >> 6, op.ar = value & 0x1F; break;
  case Field::AM_DR: op.am = value & 0x80, op.dr = value & 0x1F; break;
  case Field::SL_RR: op.sl = value >> 4, op.rr = value & 0x0F; break;
  case Field::Unused: break;
  }
}

void load_fields(Operator &op, std::span<const Field> fields, ByteView bytes) {
  for (size_t i = 0; i < std::min(fields.size(), bytes.size()); ++i) {
    // A linear detune past its range means none, and any byte but 0 AM.
    bool keep = fields[i] == Field::LinearDT || fields[i] == Field::AM;
    set_field(op, fields[i], bytes[i] & (keep ? 0xFF : field_bits(fields[i])));
  }
}

void append_fields(Bytes &out, const Operator &op,
                   std::span<const Field> fields) {
  for (Field field : fields)
    out.push_back(get_field(op, field));
}

// ---- Registers ----

/// Content of the operator registers $30, $40, ... $90.
static Field register_field(int reg) {
  constexpr Field fields[] = {Field::DT_ML, Field::TL, Field::KS_AR,
                              Field::AM_DR, Field::SR, Field::SL_RR,
                              Field::SSG};
  return fields[(reg >> 4) - 3];
}

uint8_t register_bits(int reg) {
  if (reg < 0xA0)
    return field_bits(register_field(reg));
  // $B4 also holds the speakers, which differ from note to note and are not
  // checked or taken over.
  return reg == 0xB0 ? 0x3F : 0x37;
}

bool load_registers(Patch &patch, ByteView bytes, int reg, int step) {
  bool valid = true;
  for (uint8_t byte : bytes) {
    const uint8_t value = byte & register_bits(reg);
    valid = valid && (value == byte || reg == 0xB4);
    if (reg < 0xA0)
      set_field(patch.operators[(reg >> 2) & 3], register_field(reg), value);
    else if (reg == 0xB0)
      patch.feedback = value >> 3, patch.algorithm = value & 0x07;
    else
      patch.ams = value >> 4, patch.fms = value & 0x07;
    reg += step;
  }
  return valid;
}

void append_registers(Bytes &out, const Patch &patch, int count, int reg,
                      int step) {
  for (; count > 0; --count, reg += step) {
    if (reg < 0xA0)
      out.push_back(
          get_field(patch.operators[(reg >> 2) & 3], register_field(reg)));
    else if (reg == 0xB0)
      out.push_back(uint8_t(patch.feedback << 3 | patch.algorithm));
    else
      out.push_back(uint8_t(patch.ams << 4 | patch.fms));
  }
}

} // namespace ym2612_format
