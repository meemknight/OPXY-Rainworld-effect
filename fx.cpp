#include "core.h"
#include <opxy/q31.hpp>

namespace silt {
namespace {
using opxy::i32; using opxy::u32;
const u32 mask = 2047;
const u32 lengths[4] = {1499, 1601, 1747, 1867};
i32 clamp(i32 x) { return x > 32767 ? 32767 : x < -32768 ? -32768 : x; }
i32 gain(i32 x, i32 g) { return ((x / 2) * g) / 16384; }
i32 ctl(i32 x) { return x < 0 ? 0 : static_cast<i32>(static_cast<u32>(x) >> 16); }
u32 random_word(u32& seed) {
    seed=1664525u*seed+1013904223u;
    return seed;
}
i32 read(opxy::Buffer b, const State& s, u32 line, u32 age) {
    if ((line == 4 ? s.valid : line >= 7 ? s.alias_valid : s.reverb_valid) < age) return 0;
    return b.words[line * 2048 + ((s.write - age) & mask)];
}
}
void initialize(State& s) { s = State(); }
void process(State& s, opxy::Buffer b, opxy::Channel left, opxy::Channel right, opxy::Parameters p) {
    if (!b.words || b.count < buffer_words) {
        for (u32 i=0;i<opxy::block_frames;++i) left[i]=right[i]=0;
        return;
    }
    if (!s.ready) { for (u32 j=0;j<8;++j) s.control[j]=ctl(p[j]); s.ready=1; }
    for (u32 j=0;j<8;++j) { i32 d=ctl(p[j])-s.control[j]; s.control[j]+=d/8 + ((d!=0 && d/8==0)? (d>0?1:-1):0); }
    const i32 alias=s.control[0], tone=s.control[2];
    const i32 wet=s.control[3], spread=s.control[6], verb=s.control[7];
    const u32 rate_hz=1000u+static_cast<u32>(s.control[5])*43100u/32767u;
    const u32 clock_hz=2000u+static_cast<u32>(s.control[1])*12000u/32767u;
    const u32 rate_inc=rate_hz*65536u/44100u, alias_inc=clock_hz*65536u/44100u;
    // A new random slope every 372 ms, shared by both channels. Limit
    // excursions to 0.25% and keep the endpoints and Rate clock fixed.
    if (!s.drift_blocks) {
        const i32 target=static_cast<i32>(random_word(s.drift_rng)>>16)-32768;
        s.drift_step=(target-s.drift)/256;
        s.drift_blocks=256;
    }
    --s.drift_blocks;
    s.drift+=s.drift_step;
    const i32 center=static_cast<i32>(alias_inc);
    const i32 lo=2000*65536/44100, hi=14000*65536/44100;
    i32 depth=center/400;
    if (depth>center-lo) depth=center-lo;
    if (depth>hi-center) depth=hi-center;
    const u32 tick=static_cast<u32>(center+depth*s.drift/32768);
    const i32 tracking=center/3;
    const i32 feedback=22000+gain(9700,verb);
    const i32 alias_gain=alias+gain(alias,s.control[1]/2);
    const i32 brightness=s.control[4]>16384 ? (s.control[4]-16384)*2 : 0;
    // Blend neighboring quantization-error textures to avoid abrupt changes.
    const u32 noise_pos=static_cast<u32>(s.control[4])*6u;
    const u32 noise_shift=8u+(noise_pos >> 15);
    const i32 noise_blend=static_cast<i32>(noise_pos & 32767u);
    const u32 step=1u<<noise_shift;
    const i32 half_step=static_cast<i32>(step/2);
    // Adjacent quantizer errors differ by exactly half a step in either direction.
    const i32 offset=gain(half_step,noise_blend);
    const i32 noise_level=s.control[4];
    const i32 noise_gain=noise_level+gain(noise_level,32767-noise_level)*3/2;
    if (!alias) {
        s.alias_valid=0;
        s.alias_low[0]=s.alias_low[1]=0;
        s.body_sum[0]=s.body_sum[1]=0;
    }
    for (u32 n=0;n<opxy::block_frames;++n) {
        const i32 raw[2]={left[n],right[n]};
        i32 x[2]={raw[0]/65536,raw[1]/65536};
        s.phase_rate+=rate_inc; bool rate_tick=s.phase_rate>=65536;
        if (rate_tick) s.phase_rate-=65536;
        s.phase_alias+=tick; bool alias_tick=s.phase_alias>=65536;
        if (alias_tick) s.phase_alias-=65536;
        // Shared dither keeps a centered source centered. Never perturb
        // the input sample or the clock generator with this random stream.
        const i32 jitter=s.control[4] ? static_cast<i32>(random_word(s.noise_rng)>>(32u-noise_shift))
                                        -half_step : 0;
        for (u32 c=0;c<2;++c) {
            if (rate_tick) s.held[c]=x[c];
            i32 layer=0;
            if (alias) {
                if (alias_tick) s.alias_hold[c]=x[c];
                // Low pass follows the held signal. Its high-frequency residue is
                // a colored artifact layer, not a mathematically isolated alias.
                s.alias_low[c]+=gain(s.alias_hold[c]-s.alias_low[c],tracking);
                // Reject the note before pitching the residue down. A second
                // pole at 1.46 kHz keeps low keys out of the octave layer.
                const i32 high=s.alias_hold[c]-s.alias_low[c];
                s.body_sum[c]+=3*(high-s.body_sum[c]/16);
                const i32 residue=clamp(high-s.body_sum[c]/16);
                // Two overlapping delay heads traverse the alias residue at half
                // speed. Crossfading the heads hides their resets. This shifts the
                // alias layer down an octave without changing the dry source.
                b.words[(7+c)*2048+s.write]=residue;
                i32 octave=0;
                if (tone<32767) {
                    const u32 phase=s.grain_phase;
                    const u32 other=(phase+1024u)&2047u;
                    const u32 age1=64u+(phase>>1), age2=64u+(other>>1);
                    const i32 weight=static_cast<i32>((phase<1024u?phase:2047u-phase)*32u);
                    const i32 first=read(b,s,7+c,age1), second=read(b,s,7+c,age2);
                    octave=second+gain(first-second,weight);
                }
                layer=octave+gain(residue-octave,tone);
            }
            i32 noise=0;
            if (s.control[4]) {
                // The input remains unquantized. Follow its envelope so the
                // added texture responds to the level of the sound.
                const i32 magnitude=x[c]<0 ? -x[c] : x[c];
                i32 delta=magnitude-s.noise_env[c];
                if (delta>0) s.noise_env[c]+=(delta+15)/16;
                else if (delta<0) s.noise_env[c]-=((-delta+511)/512);
                const u32 sample=static_cast<u32>(s.held[c]+jitter);
                const i32 fine=static_cast<i32>(sample & (step-1u))-half_step;
                const i32 texture=fine+((sample & step) ? offset : -offset);
                // Remove the slow component so added residue reads as grit
                // and does not add a large bass or DC offset.
                s.noise_low[c]+=(texture-s.noise_low[c])/8;
                const i32 env=s.noise_env[c]>2047 ? 32767 : s.noise_env[c]*16;
                const i32 grit=texture-s.noise_low[c];
                // Darker, rounded grit at low settings, gradually restoring
                // its bright edge as the noise control rises.
                s.noise_warm[c]+=(grit-s.noise_warm[c])/8;
                s.noise_dark[c]+=(s.noise_warm[c]-s.noise_dark[c])/8;
                const i32 dark=s.noise_dark[c]*4;
                const i32 colored=dark+gain(grit-dark,brightness);
                noise=x[c] ? gain(gain(colored,env),noise_gain)*3 : 0;
                // Limit the added layer relative to the input envelope, so high
                // settings change its character without overwhelming the sound.
                const i32 noise_limit=s.noise_env[c]/5;
                if (noise>noise_limit) noise=noise_limit;
                if (noise< -noise_limit) noise= -noise_limit;
            } else { s.noise_env[c]=0; s.noise_low[c]=0; s.noise_warm[c]=0; s.noise_dark[c]=0; }
            // Recover some image level after cutting the body. Roll off
            // the top octave of the added signal only (~9.3 kHz at -3 dB).
            const i32 image=gain(layer,alias_gain);
            const i32 added=s.held[c]-x[c]+3*image;
            s.air[c]=added+((s.air[c]-added)*5)/16;
            x[c]=clamp(x[c]+s.air[c]+noise);
        }
        s.grain_phase=(s.grain_phase+1)&2047u;
        if (alias && s.alias_valid<2048) ++s.alias_valid;
        // Fractionally interpolated moving taps give stereo movement without
        // stepping in delay time. Keep the low-frequency dry stereo intact.
        const i32 mono=(x[0]+x[1])/2;
        // Both spatial sends share one 300 Hz low cut. The moving taps
        // are already filtered when they enter the reverb.
        s.space_sum+=11*(mono-s.space_sum/256);
        const i32 bass=s.space_sum/256;
        b.words[8192+s.write]=mono-bass;
        if (spread) {
            u32 tri=(s.mod_phase >> 12)&65535u; if (tri>32767) tri=65535-tri;
            const u32 age1=380+(tri>>7), age2=690+((32767-tri)>>7);
            const i32 frac1=static_cast<i32>((tri & 127u)*256u);
            const i32 frac2=static_cast<i32>(((32767-tri)&127u)*256u);
            i32 a1=read(b,s,4,age1), a2=read(b,s,4,age2);
            i32 tap1=a1+gain(read(b,s,4,age1+1)-a1,frac1);
            i32 tap2=a2+gain(read(b,s,4,age2+1)-a2,frac2);
            x[0]=clamp(x[0]+gain(tap1,spread));
            x[1]=clamp(x[1]+gain(tap2,spread));
        }
        s.mod_phase+=1300;
        if (verb) {
            // Two short allpasses diffuse the input before the four-line network.
            i32 feed=(x[0]+x[1])/2-bass;
            for (u32 k=0;k<2;++k) {
                i32 delayed=read(b,s,5+k,k ? 337u : 113u);
                i32 out=delayed-feed/2;
                b.words[(5+k)*2048+s.write]=clamp(feed+out/2);
                feed=out;
            }
            // Only the first tap moves. Read the other three just once.
            u32 motion=(s.mod_phase >> 15)&65535u;
            if (motion>32767) motion=65535-motion;
            const u32 age=lengths[0]+(motion >> 12);
            const i32 part=static_cast<i32>((motion & 4095u)*8u);
            const i32 near=read(b,s,0,age);
            const i32 tap0=near+gain(read(b,s,0,age+1)-near,part);
            const i32 tap1=read(b,s,1,lengths[1]);
            const i32 tap2=read(b,s,2,lengths[2]);
            const i32 tap3=read(b,s,3,lengths[3]);
            // Listen before damping for clear early reflections. Only
            // the recirculating matrix sees the low-pass filters.
            const i32 r0=(tap0+tap1-tap2-tap3)/2, r1=(tap0-tap1+tap2-tap3)/2;
            i32* y=s.damp;
            y[0]+=(tap0-y[0])/4;
            y[1]+=(tap1-y[1])/4;
            y[2]+=(tap2-y[2])/4;
            y[3]+=(tap3-y[3])/4;
            const i32 sum01=y[0]+y[1], sum23=y[2]+y[3];
            const i32 diff01=y[0]-y[1], diff23=y[2]-y[3];
            b.words[s.write]=clamp(feed/2+gain((sum01+sum23)/2,feedback));
            b.words[2048+s.write]=clamp(feed/2+gain((diff01+diff23)/2,feedback));
            b.words[4096+s.write]=clamp(feed/2+gain((sum01-sum23)/2,feedback));
            b.words[6144+s.write]=clamp(feed/2+gain((diff01-diff23)/2,feedback));
            x[0]=clamp(x[0]+gain(r0,verb)); x[1]=clamp(x[1]+gain(r1,verb));
            if (s.reverb_valid<2048) ++s.reverb_valid;
        } else {
            s.reverb_valid=0;
            for (u32 k=0;k<4;++k) s.damp[k]=0;
        }
        if (!wet) { left[n]=raw[0]; right[n]=raw[1]; }
        else if (wet<=16384) {
            // First half blends dry into the existing processed signal.
            const i32 amount=wet==16384 ? 32767 : wet*2;
            const i32 dry_gain=(32767-amount)*65536, wet_gain=amount*65536;
            left[n]=opxy::q31::add(opxy::q31::multiply(raw[0],dry_gain),opxy::q31::multiply(x[0]*65536,wet_gain));
            right[n]=opxy::q31::add(opxy::q31::multiply(raw[1],dry_gain),opxy::q31::multiply(x[1]*65536,wet_gain));
        } else {
            // Second half removes the input from the processed signal, and
            // lifts the difference by up to 20%. Use the unshifted Q31 input
            // so that no 16-bit quantization residue leaks into an empty effect.
            const i32 amount=(wet-16384)*2;
            const i32 fade=amount*65536;
            for (u32 c=0;c<2;++c) {
                const i32 processed=x[c]*65536;
                const i32 removed=opxy::q31::multiply(raw[c],fade);
                const i32 difference=opxy::q31::subtract(processed,raw[c]);
                const i32 lift=opxy::q31::multiply(opxy::q31::multiply(difference,429496730),fade);
                const i32 output=opxy::q31::add(opxy::q31::subtract(processed,removed),lift);
                if (c==0) left[n]=output; else right[n]=output;
            }
        }
        s.write=(s.write+1)&mask; if (s.valid<2048) ++s.valid;
    }
}
}
