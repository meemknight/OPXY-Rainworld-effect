#pragma once
#include <opxy/effect/Effect.hpp>
#include <opxy/ui/AudioSnapshot.hpp>
#include <opxy_generated/silt/parameters.hpp>
namespace silt {
const opxy::u32 buffer_words = 8048;
struct State {
    opxy::u32 activity; ///< Blocks of display activity left, 0..80.
    opxy::u32 write, valid, phase_alias, mod_phase, ready, verb_motion, reverb_valid, alias_valid;
    opxy::u32 drift_rng, drift_blocks, noise_rng;
    opxy::i32 drift, drift_step, body_sum, air, space_sum;
    opxy::i32 alias, clock, tone, mix, noise, noise_trim, spread, reverb;
    opxy::u16 playhead; ///< Wrapping frame counter for both alias history rates.
    params::Speed speed; ///< Active read direction and speed.
    opxy::u8 speed_fade; ///< Blocks until the selected playback layer is fully audible.
    opxy::i32 alias_hold, alias_low, noise_env, noise_low, noise_warm, noise_dark, damp[4];
    opxy::i32 lastL, lastR, prev, prevHi, lastGrain;
};
void initialize(State& state);
void process(State& state, opxy::Buffer buffer, opxy::Channel left, opxy::Channel right, opxy::Parameters parameters);
/// Process one block and publish a single activity word for the display.
void process(State& state, opxy::Buffer buffer, opxy::Channel left, opxy::Channel right,
             opxy::Parameters parameters, const opxy::AudioContext& audio);
}
