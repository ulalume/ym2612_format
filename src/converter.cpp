#include "ym2612_format/converter.hpp"

#include "fields.hpp"
#include "formats.hpp"
#include "text.hpp"

#include "ym2612_format/ctrmml.hpp"
#include "ym2612_format/dmf.hpp"
#include "ym2612_format/fui.hpp"
#include "ym2612_format/fur.hpp"
#include "ym2612_format/gin.hpp"
#include "ym2612_format/ginpkg.hpp"
#include "ym2612_format/opm.hpp"
#include "ym2612_format/rym2612.hpp"
#include "ym2612_format/vgm.hpp"

namespace ym2612_format {

namespace {

struct Entry {
  FormatInfo info;
  ParseResult (*parse)(const Source &);
  Bytes (*write)(const Patch &); ///< Null for a read-only format
};

constexpr bool kText = true;

template <ParseResult (*parse)(const uint8_t *, size_t, const std::string &)>
ParseResult read(const Source &in) {
  return parse(in.data.data(), in.data.size(), in.name);
}

template <SerializeResult (*serialize)(const Patch &)>
Bytes write(const Patch &patch) {
  return get_ok(serialize(patch));
}

Entry entry(Format format, const char *name, const char *extension,
            ParseResult (*parse)(const Source &),
            Bytes (*write)(const Patch &) = nullptr, bool is_text = false,
            std::vector<std::string> aliases = {}) {
  return {{format, name, extension, true, write != nullptr, is_text,
           std::move(aliases)},
          parse,
          write};
}

/// In the order in which they are tried: formats with a signature first, then
/// those that only size and value ranges give away, the loosest (DMP) last.
const std::vector<Entry> &entries() {
  static const std::vector<Entry> list = {
      entry(Format::Vgm, "VGM/VGZ register log", "vgm", read<vgm::parse>,
            nullptr, false, {"vgz"}),
      entry(Format::Dmf, "DefleMask Module", "dmf", read<dmf::parse>),
      entry(Format::Fui, "Furnace Instrument", "fui", read<fui::parse>,
            write<fui::serialize>),
      entry(Format::Gin, "GIN (JSON)", "gin", read<gin::parse>,
            write<gin::serialize>),
      entry(Format::Ginpkg, "GINPKG (ZIP)", "ginpkg", read<ginpkg::parse>),
      entry(Format::Rym2612, "RYM2612 Preset", "rym2612", read<rym2612::parse>),
      entry(Format::Mml, "ctrmml", "mml", read<ctrmml::parse>,
            write<ctrmml::serialize>, kText),
      entry(Format::Fur, "Furnace Module", "fur", read<fur::parse>),
      entry(Format::Opm, "VOPM/MiOPMdrv", "opm", read<opm::parse>, nullptr,
            kText),
      entry(Format::Ins, "MVS Tracker MD", "ins", parse_ins),
      entry(Format::Tfi, "TFM Music Maker", "tfi", parse_tfi, write_tfi),
      entry(Format::Vgi, "VGM Music Maker", "vgi", parse_vgi, write_vgi),
      entry(Format::Eif, "Echo", "eif", parse_eif, write_eif),
      entry(Format::Tyi, "TYI", "tyi", parse_tyi, write_tyi),
      entry(Format::Spat, "Sona", "spat", parse_spat, write_spat),
      entry(Format::Y12, "Gens KMod", "y12", parse_y12, write_y12),
      entry(Format::Dat, "YM2612 Instrument Editor", "dat", parse_dat),
      entry(Format::Dmp, "DefleMask Preset", "dmp", parse_dmp, write_dmp),
  };
  return list;
}

const Entry &find(Format format) {
  auto &list = entries();
  return *std::find_if(list.begin(), list.end(),
                       [&](const Entry &e) { return e.info.format == format; });
}

ParseResult parse_entry(const Entry &entry, const Source &source) {
  ParseResult result = entry.parse(source);
  if (auto *ok = std::get_if<ParseOk>(&result))
    for (Patch &patch : ok->patches)
      patch = in_range(std::move(patch));
  return result;
}

Error unsupported(Format format, const char *what) {
  return {std::string("Format '") + format_to_extension(format) +
          "' does not support " + what};
}

} // namespace

std::optional<Format> format_from_string(const std::string &s) {
  const std::string name = lower(s.starts_with('.') ? s.substr(1) : s);
  for (const Entry &e : entries()) {
    const auto &aliases = e.info.aliases;
    if (name == e.info.extension ||
        std::find(aliases.begin(), aliases.end(), name) != aliases.end())
      return e.info.format;
  }
  return std::nullopt;
}

const char *format_to_extension(Format format) {
  return find(format).info.extension.c_str();
}

std::vector<FormatInfo> all_formats() {
  std::vector<FormatInfo> infos;
  for (const Entry &e : entries())
    infos.push_back(e.info);
  return infos;
}

ParseResult parse(const uint8_t *data, size_t size, std::optional<Format> hint,
                  const std::string &name) {
  std::optional<Error> error;
  if (hint) {
    ParseResult result = parse_as(*hint, data, size, name);
    if (is_ok(result))
      return result;
    error = get_error(result);
  }
  if (!data || size == 0)
    return Error{"Empty data"};
  for (const Entry &e : entries()) {
    if (hint == e.info.format)
      continue;
    ParseResult result = parse_entry(e, {{data, size}, name, false});
    if (is_ok(result))
      return result;
  }
  return error.value_or(Error{"Unable to detect format"});
}

ParseResult parse_as(Format format, const uint8_t *data, size_t size,
                     const std::string &name) {
  if (!data || size == 0)
    return Error{"Empty data"};
  return parse_entry(find(format), {{data, size}, name, true});
}

SerializeResult serialize(Format format, const Patch &patch) {
  const Entry &e = find(format);
  if (!e.write)
    return unsupported(format, "writing");
  return e.write(in_range(patch));
}

SerializeTextResult serialize_text(Format format, const Patch &patch) {
  const Entry &e = find(format);
  if (!e.write || !e.info.is_text)
    return unsupported(format, "text output");
  const Bytes text = e.write(in_range(patch));
  return std::string(text.begin(), text.end());
}

} // namespace ym2612_format
