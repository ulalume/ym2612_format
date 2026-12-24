#pragma once

#include "patch.hpp"
#include "result.hpp"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ym2612_format {

/// What a GINPKG file holds: a patch and the versions saved before it, each as
/// the text of a GIN file.
struct Ginpkg {
  struct Version {
    std::string uuid;      ///< 32 hexadecimal digits
    std::string timestamp; ///< Empty when the history has none
    std::string comment;
    std::string gin; ///< Empty when the file lacks it
  };

  std::string gin;               ///< The current patch
  std::string timestamp;         ///< When it was saved
  std::vector<Version> versions; ///< The oldest first

  /// Makes `patch` the current one. The one before becomes the last version.
  /// `now` is the time in ISO 8601.
  void save(const Patch &patch, const std::string &now);
};

using GinpkgResult = std::variant<Ginpkg, Error>;

/// Versions that the file's history does not list come first.
GinpkgResult read_ginpkg(const uint8_t *data, size_t size);
SerializeResult write_ginpkg(const Ginpkg &package);

} // namespace ym2612_format
