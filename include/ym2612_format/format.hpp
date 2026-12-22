#pragma once

#include "result.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace ym2612_format {

enum class Format {
  Dmp,     ///< DefleMask preset
  Dmf,     ///< DefleMask module
  Fui,     ///< Furnace instrument
  Gin,     ///< GIN (JSON)
  Ginpkg,  ///< GIN with its history (ZIP)
  Rym2612, ///< RYM2612 preset
  Mml,     ///< ctrmml
  Fur,     ///< Furnace module
  Opm,     ///< VOPM / MiOPMdrv bank
  Tfi,     ///< TFM Music Maker
  Vgi,     ///< VGM Music Maker
  Eif,     ///< Echo sound engine
  Vgm,     ///< VGM / VGZ register log
  Spat,    ///< Sona sound driver
  Tyi,     ///< TYI
  Y12,     ///< Gens KMod
  Dat,     ///< YM2612 Instrument Editor
  Ins,     ///< MVS Tracker MD
};

/// Convert a string (extension with or without dot) to a Format.
/// Returns std::nullopt if the string is not recognized.
std::optional<Format> format_from_string(const std::string &s);

/// Convert a Format to its file extension (without dot).
const char *format_to_extension(Format f);

/// Metadata about a supported format.
struct FormatInfo {
  Format format;
  std::string name;      ///< Display name (e.g. "DefleMask Preset")
  std::string extension; ///< File extension without dot (e.g. "dmp")
  bool can_read = false;
  bool can_write = false;
  bool is_text = false;             ///< True for text-based formats (MML, etc.)
  std::vector<std::string> aliases; ///< Additional extensions without dot
};

} // namespace ym2612_format
