#pragma once
#include <opxy/dsp/Noise.hpp>
#include <opxy/ui/ParameterHeader.hpp>

#include <opxy_generated/rainworld/parameters.hpp>

namespace rainworld {
/// Only the GUI owns the Q10 clocks and the independent route generator.
struct DisplayState {
    opxy::draw::PageHeader header;
    opxy::u32 time, route, weather;
    opxy::u16 delay, pause; ///< Q10 chase gap (576..831) and remaining vent pause (0..1024).
    opxy::dsp::XorShift32 chooser;
    opxy::u32 backdrop, elapsed, ambient;
};
} // namespace rainworld
