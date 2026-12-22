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
    // Blend neighboring quantization-error textures to avoid abrupt changes.
    const u32 noise_pos=static_cast<u32>(s.control[4])*6u;
    const u32 noise_shift=8u+(noise_pos >> 15);
    const i32 noise_blend=static_cast<i32>(noise_pos & 32767u);
    if (!alias) { s.alias_valid=0; s.alias_low[0]=s.alias_low[1]=0; }
    for (u32 n=0;n<opxy::block_frames;++n) {
        const i32 raw[2]={left[n],right[n]};
        i32 x[2]={raw[0]/65536,raw[1]/65536};
        s.phase_rate+=rate_inc; bool rate_tick=s.phase_rate>=65536;
        if (rate_tick) s.phase_rate-=65536;
        s.phase_alias+=alias_inc; bool alias_tick=s.phase_alias>=65536;
        if (alias_tick) s.phase_alias-=65536;
        for (u32 c=0;c<2;++c) {
            if (rate_tick) s.held[c]=x[c];
            if (alias) {
                if (alias_tick) s.alias_hold[c]=x[c];
                // Low pass follows the held signal. Its high-frequency residue is
                // a colored artifact layer, not a mathematically isolated alias.
                i32 k=static_cast<i32>(alias_inc/3); if (k>24576) k=24576;
                s.alias_low[c]+=gain(s.alias_hold[c]-s.alias_low[c],k);
                i32 residue=s.alias_hold[c]-s.alias_low[c];
                // Two overlapping delay heads traverse the alias residue at half
                // speed. Crossfading the heads hides their resets. This shifts the
                // alias layer down an octave without changing the dry source.
                b.words[(7+c)*2048+s.write]=clamp(residue);
                i32 octave=0;
                if (tone<32767) {
                    const u32 phase=s.grain_phase;
                    const u32 other=(phase+1024u)&2047u;
                    const u32 age1=64u+(phase>>1), age2=64u+(other>>1);
                    const i32 weight=static_cast<i32>((phase<1024u?phase:2047u-phase)*32u);
                    const i32 first=read(b,s,7+c,age1), second=read(b,s,7+c,age2);
                    octave=second+gain(first-second,weight);
                }
                s.tone_low[c]=gain(residue,tone)+gain(octave,32767-tone);
            } else s.tone_low[c]=0;
            i32 noise=0;
            if (s.control[4]) {
                // The input remains unquantized. Follow its envelope so the
                // added texture responds to the level of the sound.
                const i32 magnitude=x[c]<0 ? -x[c] : x[c];
                i32 delta=magnitude-s.noise_env[c];
                if (delta>0) s.noise_env[c]+=(delta+15)/16;
                else if (delta<0) s.noise_env[c]-=((-delta+511)/512);
                const u32 sample=static_cast<u32>(s.held[c]);
                const i32 q1=static_cast<i32>(sample & ((1u<<noise_shift)-1u)) - static_cast<i32>(1u<<(noise_shift-1));
                const i32 q2=static_cast<i32>(sample & ((1u<<(noise_shift+1))-1u)) - static_cast<i32>(1u<<noise_shift);
                const i32 texture=q1+gain(q2-q1,noise_blend);
                // Remove the slow component so added residue reads as grit
                // and does not add a large bass or DC offset.
                s.noise_low[c]+=(texture-s.noise_low[c])/8;
                const i32 env=s.noise_env[c]>2047 ? 32767 : s.noise_env[c]*16;
                const i32 grit=texture-s.noise_low[c];
                // Darker, rounded grit at low settings, gradually restoring
                // its bright edge as the noise control rises.
                s.noise_warm[c]+=(grit-s.noise_warm[c])/8;
                s.noise_dark[c]+=(s.noise_warm[c]-s.noise_dark[c])/8;
                const i32 brightness=s.control[4]>16384 ? (s.control[4]-16384)*2 : 0;
                const i32 dark=s.noise_dark[c]*4;
                const i32 colored=dark+gain(grit-dark,brightness);
                const i32 compensation=32767-s.control[4];
                const i32 warmed=colored+gain(colored,compensation)*3/2;
                noise=x[c] ? gain(gain(warmed,env),s.control[4])*3 : 0;
                // Limit the added layer relative to the input envelope, so high
                // settings change its character without overwhelming the sound.
                const i32 noise_limit=s.noise_env[c]/5;
                if (noise>noise_limit) noise=noise_limit;
                if (noise< -noise_limit) noise= -noise_limit;
            } else { s.noise_env[c]=0; s.noise_low[c]=0; s.noise_warm[c]=0; s.noise_dark[c]=0; }
            // Up to 50% extra alias level at the top of Clock. The dry path
            // and the independent noise layer keep their original gain.
            const i32 alias_sample=gain(s.tone_low[c],alias);
            const i32 alias_boost=gain(alias_sample,s.control[1]/2);
            x[c]=clamp(s.held[c]+noise+2*(alias_sample+alias_boost));
        }
        s.grain_phase=(s.grain_phase+1)&2047u;
        if (alias && s.alias_valid<2048) ++s.alias_valid;
        // Fractionally interpolated moving taps give stereo movement without
        // stepping in delay time. Keep the low-frequency dry stereo intact.
        const i32 mono=(x[0]+x[1])/2;
        b.words[8192+s.write]=mono;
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
            i32 feed=(x[0]+x[1])/2;
            for (u32 k=0;k<2;++k) {
                i32 delayed=read(b,s,5+k,k ? 337u : 113u);
                i32 out=delayed-feed/2;
                b.words[(5+k)*2048+s.write]=clamp(feed+out/2);
                feed=out;
            }
            i32 y[4];
            for (u32 k=0;k<4;++k) {
                i32 z;
                if (k==0) {
                    // A slow, shallow moving tap adds life to the feedback.
                    u32 motion=(s.mod_phase >> 15)&65535u;
                    if (motion>32767) motion=65535-motion;
                    const u32 age=lengths[k]+(motion >> 12);
                    const i32 part=static_cast<i32>((motion & 4095u)*8u);
                    const i32 near=read(b,s,k,age);
                    z=near+gain(read(b,s,k,age+1)-near,part);
                } else z=read(b,s,k,lengths[k]);
                s.damp[k]+=(z-s.damp[k])/4;
                y[k]=s.damp[k];
            }
            i32 h[4]={(y[0]+y[1]+y[2]+y[3])/2,(y[0]-y[1]+y[2]-y[3])/2,
                      (y[0]+y[1]-y[2]-y[3])/2,(y[0]-y[1]-y[2]+y[3])/2};
            i32 feedback=22000+gain(9700,verb);
            for (u32 k=0;k<4;++k) b.words[k*2048+s.write]=clamp(feed/2+gain(h[k],feedback));
            i32 r0=(y[0]+y[1]-y[2]-y[3])/2, r1=(y[0]-y[1]+y[2]-y[3])/2;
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
