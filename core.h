#pragma once
#include <opxy/effect.hpp>
namespace silt {
const opxy::u32 buffer_words = 18432;
struct State {
    opxy::u32 write, valid, phase_rate, phase_alias, mod_phase, ready, reverb_valid, grain_phase, alias_valid;
    opxy::u32 drift_rng, drift_blocks, noise_rng;
    opxy::i32 drift, drift_step, body_sum[2], air[2], space_sum;
    opxy::i32 control[8], held[2], alias_hold[2], alias_low[2], noise_env[2], noise_low[2], noise_warm[2], noise_dark[2], damp[4];
};
void initialize(State& state);
void process(State& state, opxy::Buffer buffer, opxy::Channel left, opxy::Channel right, opxy::Parameters parameters);
}
