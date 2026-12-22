// The macros of a patch by name; the index is the code in Furnace files.
#pragma once

#include "ym2612_format/patch.hpp"

namespace ym2612_format {

template <class Macros> struct MacroField {
  const char *name;
  Macro Macros::*member;
};

inline constexpr MacroField<ChannelMacros> kChannelMacros[] = {
    {"volume", &ChannelMacros::volume},
    {"arpeggio", &ChannelMacros::arpeggio},
    {"duty", &ChannelMacros::duty},
    {"wave", &ChannelMacros::wave},
    {"pitch", &ChannelMacros::pitch},
    {"ex1", &ChannelMacros::ex1},
    {"ex2", &ChannelMacros::ex2},
    {"ex3", &ChannelMacros::ex3},
    {"algorithm", &ChannelMacros::algorithm},
    {"feedback", &ChannelMacros::feedback},
    {"fms", &ChannelMacros::fms},
    {"ams", &ChannelMacros::ams},
    {"pan_left", &ChannelMacros::pan_left},
    {"pan_right", &ChannelMacros::pan_right},
    {"phase_reset", &ChannelMacros::phase_reset},
};

inline constexpr MacroField<OperatorMacros> kOperatorMacros[] = {
    {"tl", &OperatorMacros::tl}, {"ar", &OperatorMacros::ar},
    {"dr", &OperatorMacros::dr}, {"d2r", &OperatorMacros::d2r},
    {"rr", &OperatorMacros::rr}, {"sl", &OperatorMacros::sl},
    {"dt", &OperatorMacros::dt}, {"ml", &OperatorMacros::ml},
    {"rs", &OperatorMacros::rs}, {"ssg", &OperatorMacros::ssg},
    {"am", &OperatorMacros::am},
};

} // namespace ym2612_format
