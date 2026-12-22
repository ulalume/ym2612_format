#pragma once

#include <cstdint>

namespace ym2612_format {

// The register holds 0-3 for 0 to +3 and 5-7 for -1 to -3; 4 is another zero.
// Linear values are 0-6 for -3 to +3.

/// 7 counts as +3, any other value out of range as no detune.
inline uint8_t detune_from_linear(int linear) {
  constexpr uint8_t values[] = {7, 6, 5, 0, 1, 2, 3, 3};
  return linear >= 0 && linear < 8 ? values[linear] : 0;
}

inline uint8_t detune_to_linear(int detune) {
  constexpr uint8_t values[] = {3, 4, 5, 6, 3, 2, 1, 0};
  return detune >= 0 && detune < 8 ? values[detune] : 3;
}

} // namespace ym2612_format
