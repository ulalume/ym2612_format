// The macros of a patch by their code in Furnace files and by name.
#pragma once

#include "ym2612_format/patch.hpp"

namespace ym2612_format {

template <class Macros> struct MacroField {
  uint8_t code;
  const char *name;
  Macro Macros::*member;
};

inline constexpr MacroField<ChannelMacros> kChannelMacros[] = {
    {0, "volume", &ChannelMacros::volume},
    {1, "arpeggio", &ChannelMacros::arpeggio},
    {2, "duty", &ChannelMacros::duty},
    {3, "wave", &ChannelMacros::wave},
    {4, "pitch", &ChannelMacros::pitch},
    {5, "ex1", &ChannelMacros::ex1},
    {6, "ex2", &ChannelMacros::ex2},
    {7, "ex3", &ChannelMacros::ex3},
    {8, "algorithm", &ChannelMacros::algorithm},
    {9, "feedback", &ChannelMacros::feedback},
    {10, "fms", &ChannelMacros::fms},
    {11, "ams", &ChannelMacros::ams},
    {12, "pan_left", &ChannelMacros::pan_left},
    {13, "pan_right", &ChannelMacros::pan_right},
    {14, "phase_reset", &ChannelMacros::phase_reset},
    {15, "ex4", &ChannelMacros::ex4},
};

/// The other codes are parameters that the YM2612 lacks.
inline constexpr MacroField<OperatorMacros> kOperatorMacros[] = {
    {0, "am", &OperatorMacros::am},    {1, "ar", &OperatorMacros::ar},
    {2, "dr", &OperatorMacros::dr},    {3, "ml", &OperatorMacros::ml},
    {4, "rr", &OperatorMacros::rr},    {5, "sl", &OperatorMacros::sl},
    {6, "tl", &OperatorMacros::tl},    {8, "rs", &OperatorMacros::rs},
    {9, "dt", &OperatorMacros::dt},    {10, "d2r", &OperatorMacros::d2r},
    {11, "ssg", &OperatorMacros::ssg},
};

} // namespace ym2612_format
