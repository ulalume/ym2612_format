// One reader per format, and a writer for the formats that can be written.
// converter.cpp holds the table.
#pragma once

#include "bytes.hpp"
#include "ym2612_format/result.hpp"

#include <string>

namespace ym2612_format {

/// What a reader gets; `data` is never empty.
struct Source {
  ByteView data;
  const std::string &name; ///< Name for a patch the file gives none
  /// The caller named the format, so a damaged file is repaired where that is
  /// possible. Otherwise the format is only being tried.
  bool chosen;
};

/// Name for a patch that the file gives none.
inline std::string numbered_name(const std::string &file, const char *fallback,
                                 const std::string &number) {
  return (file.empty() ? fallback : file) + "_" + number;
}

ParseResult parse_dat(const Source &in);
ParseResult parse_dmf(const Source &in);
ParseResult parse_dmp(const Source &in);
ParseResult parse_eif(const Source &in);
ParseResult parse_fui(const Source &in);
ParseResult parse_fur(const Source &in);
ParseResult parse_gin(const Source &in);
ParseResult parse_ginpkg(const Source &in);
ParseResult parse_ins(const Source &in);
ParseResult parse_mml(const Source &in);
ParseResult parse_opm(const Source &in);
ParseResult parse_rym2612(const Source &in);
ParseResult parse_spat(const Source &in);
ParseResult parse_tfi(const Source &in);
ParseResult parse_tyi(const Source &in);
ParseResult parse_vgi(const Source &in);
ParseResult parse_vgm(const Source &in);
ParseResult parse_y12(const Source &in);

// Writers get a patch whose values are all in range.
Bytes write_dmp(const Patch &patch);
Bytes write_eif(const Patch &patch);
Bytes write_fui(const Patch &patch);
Bytes write_gin(const Patch &patch);
Bytes write_mml(const Patch &patch);
Bytes write_spat(const Patch &patch);
Bytes write_tfi(const Patch &patch);
Bytes write_tyi(const Patch &patch);
Bytes write_vgi(const Patch &patch);
Bytes write_y12(const Patch &patch);
/// See serialize_over().
Bytes write_fui_over(const Patch &patch, ByteView file);

} // namespace ym2612_format
