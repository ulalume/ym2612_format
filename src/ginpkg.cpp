// GINPKG, a ZIP archive with a patch and its history.
//
// current.gin is the patch. history.json names the older versions, each in
// <uuid>.gin, with their timestamps.
#include "ym2612_format/ginpkg.hpp"

#include "formats.hpp"
#include "json.hpp"
#include "ym2612_format/converter.hpp"

#include <miniz.h>

#include <algorithm>
#include <iterator>
#include <memory>
#include <optional>
#include <random>

namespace ym2612_format {

namespace {

constexpr const char *kCurrentFile = "current.gin";
constexpr const char *kHistoryFile = "history.json";
constexpr std::string_view kExtension = ".gin";
constexpr const char *kHexDigits = "0123456789abcdef";
constexpr size_t kUuidDigits = 32;

/// A random (version 4) UUID.
std::string new_uuid() {
  std::random_device random;
  std::string uuid;
  for (size_t i = 0; i < kUuidDigits; ++i)
    uuid += kHexDigits[random() % 16];
  uuid[12] = '4';
  uuid[16] = kHexDigits[8 + random() % 4];
  return uuid;
}

std::optional<std::string> read_entry(mz_zip_archive &archive,
                                      const std::string &name) {
  size_t size = 0;
  void *data =
      mz_zip_reader_extract_file_to_heap(&archive, name.c_str(), &size, 0);
  if (!data)
    return std::nullopt;
  std::string text(static_cast<const char *>(data), size);
  mz_free(data);
  return text;
}

/// The text at `key`; empty when there is none.
std::string text_at(const Json &json, std::string_view key) {
  auto *value = json.find(key);
  return value && value->is_string() ? value->string() : std::string{};
}

void read_history(Ginpkg &package, const std::string &text) {
  const Json json = Json::parse(text);
  if (auto *current = json.find("current"))
    package.timestamp = text_at(*current, "timestamp");
  if (auto *versions = json.find("versions"))
    for (const Json &version : versions->array())
      if (auto uuid = text_at(version, "uuid"); !uuid.empty())
        package.versions.push_back({std::move(uuid),
                                    text_at(version, "timestamp"),
                                    text_at(version, "comment"),
                                    {}});
}

/// The versions that the history lacks, in the order of the archive.
std::vector<Ginpkg::Version> unlisted_versions(const Ginpkg &package,
                                               mz_zip_archive &archive) {
  std::vector<Ginpkg::Version> versions;
  for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&archive); ++i) {
    mz_zip_archive_file_stat stat;
    if (!mz_zip_reader_file_stat(&archive, i, &stat))
      continue;
    std::string_view name = stat.m_filename;
    if (!name.ends_with(kExtension))
      continue;
    name.remove_suffix(kExtension.size());
    if (name.size() == kUuidDigits &&
        name.find_first_not_of(kHexDigits) == name.npos &&
        std::none_of(package.versions.begin(), package.versions.end(),
                     [&](const auto &listed) { return listed.uuid == name; }))
      versions.push_back({std::string(name), {}, {}, {}});
  }
  return versions;
}

/// Notes in `warnings` a history that cannot be read; it counts as none.
GinpkgResult read_package(ByteView data, std::vector<std::string> &warnings) {
  mz_zip_archive archive{};
  if (!mz_zip_reader_init_mem(&archive, data.data(), data.size(), 0))
    return Error{"Failed to open GINPKG as ZIP"};
  std::unique_ptr<mz_zip_archive, decltype(&mz_zip_reader_end)> close(
      &archive, mz_zip_reader_end);

  auto current = read_entry(archive, kCurrentFile);
  if (!current)
    return Error{"GINPKG missing current.gin"};
  Ginpkg package;
  package.gin = std::move(*current);
  if (auto history = read_entry(archive, kHistoryFile)) {
    try {
      read_history(package, *history);
    } catch (const std::exception &e) {
      warnings.push_back(std::string("Failed to parse history.json: ") +
                         e.what());
    }
  }
  auto unlisted = unlisted_versions(package, archive);
  package.versions.insert(package.versions.begin(),
                          std::make_move_iterator(unlisted.begin()),
                          std::make_move_iterator(unlisted.end()));
  for (auto &version : package.versions)
    version.gin = read_entry(archive, version.uuid + std::string(kExtension))
                      .value_or("");
  return package;
}

std::string history_text(const Ginpkg &package) {
  Json::Array versions;
  for (const auto &version : package.versions) {
    Json::Object entry = {{"uuid", version.uuid},
                          {"timestamp", version.timestamp}};
    if (!version.comment.empty())
      entry["comment"] = version.comment;
    versions.push_back(std::move(entry));
  }
  return Json(Json::Object{
                  {"current", Json::Object{{"timestamp", package.timestamp}}},
                  {"versions", std::move(versions)}})
      .dump(true);
}

} // namespace

void Ginpkg::save(const Patch &patch, const std::string &now) {
  if (!gin.empty())
    versions.push_back(
        {new_uuid(), timestamp.empty() ? now : timestamp, {}, std::move(gin)});
  const Bytes text = get_ok(serialize(Format::Gin, patch));
  gin.assign(text.begin(), text.end());
  timestamp = now;
}

GinpkgResult read_ginpkg(const uint8_t *data, size_t size) {
  std::vector<std::string> warnings;
  return read_package({data, size}, warnings);
}

SerializeResult write_ginpkg(const Ginpkg &package) {
  mz_zip_archive archive{};
  if (!mz_zip_writer_init_heap(&archive, 0, 0))
    return Error{"Failed to create a ZIP"};
  std::unique_ptr<mz_zip_archive, decltype(&mz_zip_writer_end)> close(
      &archive, mz_zip_writer_end);

  auto add = [&](const std::string &name, const std::string &text) {
    return mz_zip_writer_add_mem(&archive, name.c_str(), text.data(),
                                 text.size(), MZ_NO_COMPRESSION) != 0;
  };
  bool ok = add(kCurrentFile, package.gin) &&
            add(kHistoryFile, history_text(package));
  for (const auto &version : package.versions)
    ok = ok && (version.gin.empty() ||
                add(version.uuid + std::string(kExtension), version.gin));

  void *data = nullptr;
  size_t size = 0;
  if (!ok || !mz_zip_writer_finalize_heap_archive(&archive, &data, &size))
    return Error{"Failed to write GINPKG as ZIP"};
  Bytes bytes(static_cast<uint8_t *>(data),
              static_cast<uint8_t *>(data) + size);
  mz_free(data);
  return bytes;
}

ParseResult parse_ginpkg(const Source &in) {
  std::vector<std::string> warnings;
  auto read = read_package(in.data, warnings);
  if (!is_ok(read))
    return get_error(read);
  const Ginpkg &package = get_ok(read);

  std::vector<Patch> patches;
  auto add = [&](const std::string &gin, std::string timestamp) {
    const Bytes data(gin.begin(), gin.end());
    ParseResult result = parse_gin({data, in.name, in.chosen});
    if (is_ok(result)) {
      // The timestamp becomes part of file names.
      std::replace(timestamp.begin(), timestamp.end(), ':', '-');
      patches.push_back(get_ok(result).patches[0]);
      patches.back().name += "_" + timestamp;
    }
    return result;
  };

  auto result = add(package.gin,
                    package.timestamp.empty() ? "current" : package.timestamp);
  if (!is_ok(result))
    return Error{"Failed to parse current.gin: " + get_error(result).message};
  for (const auto &version : package.versions) {
    if (version.timestamp.empty())
      continue;
    if (version.gin.empty())
      warnings.push_back("Missing snapshot " + version.uuid + ".gin");
    else if (!is_ok(add(version.gin, version.timestamp)))
      warnings.push_back("Failed to parse snapshot " + version.uuid + ".gin");
  }
  return ParseOk{std::move(patches), std::move(warnings)};
}

} // namespace ym2612_format
