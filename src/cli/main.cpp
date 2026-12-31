#include "ym2612_format/converter.hpp"

#include "json.hpp"
#include "macros.hpp"
#include "text.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>

namespace fs = std::filesystem;
using namespace ym2612_format;

namespace {

constexpr const char *kConvertUsage =
    " convert <input> -o <output> [-f <format>]\n";
constexpr const char *kInfoUsage = " info [--json] <input> [<input2> ...]\n";

int usage(const std::string &program) {
  std::cerr << "Usage:\n"
            << "  " << program << kConvertUsage << "  " << program << kInfoUsage
            << "  " << program << " formats\n"
            << "\n"
            << "Commands:\n"
            << "  convert   Convert between YM2612 patch formats\n"
            << "  info      Display patch information\n"
            << "  formats   List supported formats\n";
  return 1;
}

int fail(const std::string &message) {
  std::cerr << "Error: " << message << "\n";
  return 1;
}

std::string quoted(const fs::path &path) { return '"' + path.string() + '"'; }

/// Empty when the file cannot be read.
std::vector<uint8_t> read_file(const fs::path &path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

bool write_file(const fs::path &path, const std::vector<uint8_t> &data) {
  std::ofstream file(path, std::ios::binary);
  file.write(reinterpret_cast<const char *>(data.data()),
             static_cast<std::streamsize>(data.size()));
  return file.good();
}

ParseResult parse_file(const std::vector<uint8_t> &data, const fs::path &path) {
  return parse(data.data(), data.size(),
               format_from_string(path.extension().string()),
               path.stem().string());
}

// ---- formats ----

int run_formats() {
  std::cout << "Supported formats:\n\n";
  for (const FormatInfo &info : all_formats())
    std::cout << "  ." << info.extension << "  " << info.name << "  [read"
              << (info.can_write ? "/write]" : "]")
              << (info.is_text ? " (text)" : "") << "\n";
  return 0;
}

// ---- info ----

template <class Macros, size_t N>
void print_macros(const std::string &title, const Macros &macros,
                  const MacroField<Macros> (&fields)[N]) {
  if (macros.empty())
    return;
  std::cout << title;
  const char *separator = "";
  for (auto [code, name, member] : fields)
    if (const Macro &macro = macros.*member; !macro.empty()) {
      std::cout << separator << name << "(" << macro.values.size() << ")";
      separator = ", ";
    }
  std::cout << "\n";
}

void print_patch(const Patch &patch, const std::string &number) {
  auto on = [](bool value) { return value ? "on" : "off"; };
  std::cout << "--- Patch" << number << " ---\n"
            << "Name:      " << patch.name << "\n"
            << "Algorithm: " << int(patch.algorithm) << "\n"
            << "Feedback:  " << int(patch.feedback) << "\n"
            << "AMS:       " << int(patch.ams) << "\n"
            << "FMS:       " << int(patch.fms) << "\n"
            << "LFO:       " << on(patch.lfo_enable)
            << " freq=" << int(patch.lfo_frequency) << "\n"
            << "Panning:   L=" << on(patch.left) << " R=" << on(patch.right)
            << "\n";
  int index = 0;
  for (const Operator &op : patch.operators) {
    std::cout << "  OP" << ++index << ": AR=" << int(op.ar)
              << " DR=" << int(op.dr) << " SR=" << int(op.sr)
              << " RR=" << int(op.rr) << " SL=" << int(op.sl)
              << " TL=" << int(op.tl) << " KS=" << int(op.ks)
              << " ML=" << int(op.ml) << " DT=" << int(op.dt);
    if (op.ssg_enable)
      std::cout << " SSG=" << int(op.ssg);
    std::cout << (op.am ? " AM" : "") << (op.enable ? "" : " (disabled)")
              << "\n";
  }
  print_macros("Macros:    ", patch.macros, kChannelMacros);
  for (size_t i = 0; i < 4; ++i)
    print_macros("OP" + std::to_string(i + 1) + " Macros: ",
                 patch.operator_macros[i], kOperatorMacros);
}

Json to_json(const Patch &patch, const std::string &file) {
  // The instrument without its number: "@1 fm ; name\n..."
  const std::string mml = get_ok(serialize_text(Format::Mml, patch));
  return Json::Object{{"file", file},
                      {"name", patch.name},
                      {"algorithm", patch.algorithm},
                      {"feedback", patch.feedback},
                      {"has_macros", patch.has_macros()},
                      {"mml", mml.substr(mml.find(';'))}};
}

/// Replaces what is not UTF-8, as names are bytes from the file.
std::string valid_utf8(std::string_view text) {
  std::string out;
  while (!text.empty()) {
    const auto lead = static_cast<unsigned char>(text[0]);
    const size_t size = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
    uint32_t code = lead & (size == 1 ? 0x7F : 0xFF >> (size + 1));
    bool valid =
        (lead < 0x80 || (lead >= 0xC2 && lead <= 0xF4)) && size <= text.size();
    for (size_t i = 1; valid && i < size; ++i) {
      valid = (text[i] & 0xC0) == 0x80;
      code = code << 6 | (text[i] & 0x3F);
    }
    constexpr uint32_t smallest[] = {0, 0, 0x80, 0x800, 0x10000};
    valid = valid && code >= smallest[size] && code <= 0x10FFFF &&
            (code < 0xD800 || code > 0xDFFF);
    out += valid ? text.substr(0, size) : "\xEF\xBF\xBD";
    text.remove_prefix(valid ? size : 1);
  }
  return out;
}

/// With `as_json`, errors become warnings in the output and the exit code is 0.
int run_info(const std::vector<fs::path> &paths, bool as_json) {
  Json::Array patches, warnings;
  bool failed = false;
  auto error = [&](const std::string &json_text, const std::string &text) {
    failed = true;
    if (as_json)
      warnings.push_back(json_text);
    else
      fail(text);
  };

  for (const fs::path &path : paths) {
    const std::string file = path.filename().string();
    const std::vector<uint8_t> data = read_file(path);
    if (data.empty()) {
      error("could not read " + path.string(),
            "could not read " + quoted(path));
      continue;
    }
    const ParseResult result = parse_file(data, path);
    if (!is_ok(result)) {
      const std::string &message = get_error(result).message;
      error(path.string() + ": " + message, message);
      continue;
    }
    const auto &[found, file_warnings] = get_ok(result);
    for (const std::string &warning : file_warnings)
      if (as_json)
        warnings.push_back(file + ": " + warning);
      else
        std::cerr << "Warning: " << warning << "\n";
    if (found.empty())
      error(file + ": no patches found", "no patches found in " + quoted(path));
    for (size_t i = 0; i < found.size(); ++i)
      if (as_json)
        patches.push_back(to_json(found[i], file));
      else
        print_patch(found[i],
                    found.size() > 1 ? " #" + std::to_string(i + 1) : "");
  }

  if (!as_json)
    return failed;
  const Json out = Json::Object{{"patches", std::move(patches)},
                                {"warnings", std::move(warnings)}};
  std::cout << valid_utf8(out.dump(false)) << "\n";
  return 0;
}

// ---- convert ----

/// File name for a patch: characters no file system takes are replaced, and a
/// name already in `used` gets a number.
std::string unique_file_stem(const Patch &patch, size_t number,
                             std::set<std::string> &used) {
  constexpr std::string_view reserved = "<>:\"/\\|?*";
  std::string stem = patch.name;
  std::replace_if(
      stem.begin(), stem.end(),
      [&](char c) {
        return static_cast<unsigned char>(c) < 0x20 ||
               reserved.find(c) != reserved.npos;
      },
      '_');
  if (stem.find_first_not_of(". ") == stem.npos)
    stem = std::to_string(number);
  // Compared in lower case, since the file system may ignore case.
  std::string unique = stem;
  for (int n = 2; !used.insert(lower(unique)).second; ++n)
    unique = stem + "_" + std::to_string(n);
  return unique;
}

/// Several patches go to a folder with the name of the output file.
int convert_all(const std::vector<Patch> &patches, Format format,
                const fs::path &output) {
  const fs::path folder = output.parent_path() / output.stem();
  std::error_code error;
  fs::create_directories(folder, error);
  if (error || !fs::is_directory(folder))
    return fail("could not create output directory " + quoted(folder) +
                (error ? ": " + error.message() : ""));

  int exit_code = 0;
  std::set<std::string> used;
  for (size_t i = 0; i < patches.size(); ++i) {
    const SerializeResult result = serialize(format, patches[i]);
    if (!is_ok(result)) {
      exit_code = fail("patch " + std::to_string(i + 1) + ": " +
                       get_error(result).message);
      continue;
    }
    const fs::path path = folder / (unique_file_stem(patches[i], i + 1, used) +
                                    output.extension().string());
    if (write_file(path, get_ok(result)))
      std::cout << path.string() << "\n";
    else
      exit_code = fail("could not write " + quoted(path));
  }
  return exit_code;
}

int run_convert(const fs::path &input, const fs::path &output,
                std::string format_name) {
  const std::vector<uint8_t> data = read_file(input);
  if (data.empty())
    return fail("could not read " + quoted(input));
  const ParseResult parsed = parse_file(data, input);
  if (!is_ok(parsed))
    return fail(get_error(parsed).message);
  const auto &[patches, warnings] = get_ok(parsed);
  for (const std::string &warning : warnings)
    std::cerr << "Warning: " << warning << "\n";
  if (patches.empty())
    return fail("no patches found");

  if (format_name.empty())
    format_name = output.extension().string();
  const auto format = format_from_string(format_name);
  if (!format)
    return fail("unknown output format '" + format_name + "'");
  if (patches.size() > 1)
    return convert_all(patches, *format, output);

  const SerializeResult result = serialize(*format, patches[0]);
  if (!is_ok(result))
    return fail(get_error(result).message);
  if (!write_file(output, get_ok(result)))
    return fail("could not write " + quoted(output));
  std::cout << output.filename().string() << "\n";
  return 0;
}

} // namespace

int main(int argc, char *argv[]) {
  const std::string program = argv[0];
  std::vector<std::string> args(argv + std::min(argc, 2), argv + argc);
  const std::string command = argc > 1 ? argv[1] : "";

  if (command == "formats")
    return run_formats();

  if (command == "info") {
    const bool as_json = std::erase(args, "--json") > 0;
    if (args.empty()) {
      std::cerr << "Usage: " << program << kInfoUsage;
      return 1;
    }
    return run_info({args.begin(), args.end()}, as_json);
  }

  if (command == "convert") {
    if (args.empty()) {
      std::cerr << "Usage: " << program << kConvertUsage;
      return 1;
    }
    std::string output, format;
    for (size_t i = 1; i + 1 < args.size(); ++i)
      if (args[i] == "-o")
        output = args[++i];
      else if (args[i] == "-f")
        format = args[++i];
    if (output.empty())
      return fail("-o <output> is required");
    return run_convert(args[0], output, format);
  }

  return usage(program);
}
