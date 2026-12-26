#pragma once
#include <opxy/effect/Effect.hpp>
#include <opxy/ui/AudioSnapshot.hpp>
namespace rainworld {
const opxy::u32 buffer_words = 6016;
struct State {
    opxy::u32 activity; ///< Blocks of display activity left, 0..80.
    opxy::u32 write, valid, phase_alias, mod_phase, ready, verb_motion, reverb_valid, alias_valid;
    opxy::u32 drift_rng, drift_blocks, noise_rng;
    opxy::i32 drift, drift_step, body_sum, air, space_sum;
    opxy::i32 alias, clock, tone, mix, noise, noise_trim, spread, reverb;
    opxy::i32 alias_trim; ///< Q15 gain reduction for hot alias sums, 0..28672.
    opxy::i32 tape; ///< Smoothed Saturation amount, Q15.
    opxy::i32 tape_out; ///< Previous weighted saturation sample, half gain in Q30.
    opxy::i32 alias_hold, alias_low, noise_env, noise_low, noise_warm, noise_dark, damp[4];
    opxy::i32 lastL, lastR, prev, prevHi, lastGrain;
};
void initialize(State& state);
void process(State& state, opxy::Buffer buffer, opxy::Channel left, opxy::Channel right, opxy::Parameters parameters);
/// Process one block and publish a single activity word for the display.
void process(State& state, opxy::Buffer buffer, opxy::Channel left, opxy::Channel right,
             opxy::Parameters parameters, const opxy::AudioContext& audio);
}
