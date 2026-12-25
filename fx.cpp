#include "core.h"
#include <opxy/hardware/Facts.hpp>
#include <opxy/math/Q15.hpp>
#include <opxy/math/Q31.hpp>
#include <opxy_generated/silt/parameters.hpp>

namespace silt {
namespace {
using opxy::i32; using opxy::u32;
const u32 mask = 2047;
const u32 lengths[4] = {1499, 1601, 1747, 1867};
using opxy::q15::saturate;
i32 gain(i32 x, i32 g) { return ((x / 2) * g) / 16384; }
/// For Q15 differences with gain <= 1, or one Q15 sample with gain <= 1.5.
/// These products fit i32. Keep gain() for the wider noise and spread paths.
i32 scale15(i32 x, i32 g) { return (x*g)/32768; }
// Keep the original 15-bit truncation and one smoothing step per block.
i32 smooth(i32& value, opxy::parameters::NormalizedValue input, bool ready) {
    const i32 target=input.toQ31()/65536;
    const i32 delta=target-value;
    const i32 step=delta/8;
    if (!ready) value=target;
    else if (delta) value+=step ? step : (delta>0 ? 1 : -1);
    return value;
}
u32 random_word(u32& seed) {
    seed=1664525u*seed+1013904223u;
    return seed;
}
/// Exact floor(envelope/5) for 0..32768, without a division per sample.
/// The approximation to 1/5 adds at most 0.025 to the quotient, while
/// a nonintegral quotient is always at least 0.2 below the next integer.
i32 noiseLimit(i32 envelope) {
    return static_cast<i32>((static_cast<u32>(envelope)*52429u)>>18);
}
/// Scale Q31 by a nonnegative Q31 gain. Keep the high word (Q30), with
/// at most one Q31 count lost. The bias makes the shift nonnegative.
i32 scaleQ31(i32 x, i32 gain_q31) {
    const opxy::i64 product=opxy::q31::wide(x,gain_q31);
    const i32 hi=static_cast<i32>((product+(opxy::i64{1}<<62))>>32)-1073741824;
    return hi*2;
}
/// Average two Q31 channels without overflow. The dry path stays stereo.
/// Dividing before adding loses at most one Q31 count.
inline i32 centerSample(i32 left, i32 right) {
    return left/2+right/2;
}
/// Fade out the mono input above Mix 100. The small compensating lift
/// uses a fixed Q31 gain for each block, up to 20% at full travel.
inline i32 isolate(i32 input, i32 wet_sample, i32 removed, i32 liftGain) {
    const i32 processed=wet_sample*65536;
    const i32 difference=opxy::q31::subtract(processed,input);
    const i32 lift=scaleQ31(difference,liftGain);
    return opxy::q31::add(opxy::q31::subtract(processed,removed),lift);
}
/// Read one delayed sample, or silence until the line has filled after a reset.
/// Line 4 contains Spread. Lines 0 through 3, 5 and 6 belong to Reverb.
template <u32 Line>
i32 read(opxy::Buffer b, u32 pos, u32 valid, u32 age) {
    if (valid<age) return 0;
    return b.words[Line*2048+((pos-age)&mask)];
}
}
void initialize(State& s) { s = State(); }
void process(State& s, opxy::Buffer b, opxy::Channel left, opxy::Channel right, opxy::Parameters p) {
    if (!b.words || b.count < buffer_words) {
        for (u32 i=0;i<opxy::block_frames;++i) left[i]=right[i]=0;
        return;
    }
    const params::Values controls{p};
    const i32 alias=smooth(s.alias,controls.alias(),s.ready);
    const i32 clock=smooth(s.clock,controls.clock(),s.ready);
    const i32 tone=smooth(s.tone,controls.tone(),s.ready);
    const i32 wet=smooth(s.mix,controls.mix(),s.ready);
    const i32 noise_level=smooth(s.noise,controls.noise(),s.ready);
    const i32 rate=smooth(s.rate,controls.rate(),s.ready);
    const i32 spread=smooth(s.spread,controls.spread(),s.ready);
    const i32 verb=smooth(s.reverb,controls.reverb(),s.ready);
    s.ready=1;
    constexpr u32 sample_rate=opxy::hardware::kSampleRate;
    const u32 rate_hz=1000u+static_cast<u32>(rate)*(sample_rate-1000u)/32767u;
    const u32 clock_hz=2000u+static_cast<u32>(clock)*12000u/32767u;
    const u32 rate_inc=rate_hz*65536u/sample_rate, alias_inc=clock_hz*65536u/sample_rate;
    // A new random slope every 372 ms, for the alias clock. Limit
    // excursions to 0.25% and keep the endpoints and Rate clock fixed.
    if (!s.drift_blocks) {
        const i32 target=static_cast<i32>(random_word(s.drift_rng)>>16)-32768;
        s.drift_step=(target-s.drift)/256;
        s.drift_blocks=256;
    }
    --s.drift_blocks;
    s.drift+=s.drift_step;
    const i32 center=static_cast<i32>(alias_inc);
    const i32 lo=2000*65536/sample_rate, hi=14000*65536/sample_rate;
    // Center is 2972..20805. Use unsigned quotients so the native
    // compiler can use the same constant-divisor path as the clocks.
    i32 depth=static_cast<i32>(alias_inc/400u);
    if (depth>center-lo) depth=center-lo;
    if (depth>hi-center) depth=hi-center;
    const u32 tick=static_cast<u32>(center+depth*s.drift/32768);
    const i32 tracking=static_cast<i32>(alias_inc/3u);
    const i32 feedback=22000+gain(9700,verb);
    const i32 alias_gain=alias+gain(alias,clock/2);
    const i32 brightness=noise_level>16384 ? (noise_level-16384)*2 : 0;
    // Blend neighboring quantization-error textures to avoid abrupt changes.
    const u32 noise_pos=static_cast<u32>(noise_level)*6u;
    const u32 noise_shift=8u+(noise_pos >> 15);
    const i32 noise_blend=static_cast<i32>(noise_pos & 32767u);
    const u32 step=1u<<noise_shift;
    const i32 half_step=static_cast<i32>(step/2);
    // Adjacent quantizer errors differ by exactly half a step in either direction.
    const i32 offset=gain(half_step,noise_blend);
    const i32 noise_gain=noise_level+gain(noise_level,32767-noise_level)*3/2;
    if (!alias) {
        s.alias_valid=0;
        s.alias_low=s.body_sum=0;
    }
    if (!noise_level) {
        s.noise_env=s.noise_low=s.noise_warm=s.noise_dark=0;
    }
    if (!verb) {
        s.reverb_valid=0;
        for (u32 k=0;k<4;++k) s.damp[k]=0;
    }
    // Fold down the wet input only. Stage the mono texture in wet_l,
    // then create a stereo return with Spread and the reverb matrix.
    opxy::i16 wet_l[opxy::block_frames], wet_r[opxy::block_frames];
    // At full Rate the input is held for exactly one sample. Wait for
    // the high-cut filter to empty before skipping the degradation stage.
    if (!alias && !noise_level && rate_inc==65536u && !s.air) {
        s.phase_alias=(s.phase_alias+opxy::block_frames*tick)&65535u;
        for (u32 n=0;n<opxy::block_frames;++n)
            wet_l[n]=static_cast<opxy::i16>(centerSample(left[n],right[n])/65536);
        s.held=wet_l[opxy::block_frames-1];
    } else {
        for (u32 n=0;n<opxy::block_frames;++n) {
            const i32 input=centerSample(left[n],right[n])/65536;
            s.phase_rate+=rate_inc; bool rate_tick=s.phase_rate>=65536;
            s.phase_rate&=65535u;
            s.phase_alias+=tick; bool alias_tick=s.phase_alias>=65536;
            s.phase_alias&=65535u;
            if (rate_tick) s.held=input;
            if (alias && alias_tick) s.alias_hold=input;
            // The two heads share a phase with the write cursor, even when
            // Alias is off. Their offsets differ by half of the 1024-frame span.
            const u32 pos=s.write+n;
            const u32 age1=64u+(pos>>1), age2=64u+((pos^1024u)>>1);
            const i32 weight=static_cast<i32>(pos<1024u?pos:2047u-pos);
            // Dither only the texture, using a separate random stream.
            const i32 jitter=noise_level ? static_cast<i32>(random_word(s.noise_rng)>>(32u-noise_shift))
                                            -half_step : 0;
            i32 layer=0;
            if (alias) {
                // Low pass follows the held signal. Its high-frequency residue is
                // a colored artifact layer, not a mathematically isolated alias.
                s.alias_low+=scale15(s.alias_hold-s.alias_low,tracking);
                // Reject the note before pitching the residue down. A second
                // pole at 1.46 kHz keeps low keys out of the octave layer.
                const i32 high=s.alias_hold-s.alias_low;
                s.body_sum+=3*(high-s.body_sum/16);
                const i32 residue=saturate(high-s.body_sum/16);
                // Two overlapping delay heads traverse the alias residue at half
                // speed. Crossfading the heads hides their resets. This shifts the
                // alias layer down an octave without changing the dry source.
                b.words[7*2048+pos]=residue;
                i32 octave=0;
                if (tone<32767) {
                    const i32* line=b.words+7*2048;
                    const i32 first=s.alias_valid+n>=age1 ? line[(pos-age1)&mask] : 0;
                    const i32 second=s.alias_valid+n>=age2 ? line[(pos-age2)&mask] : 0;
                    octave=second+(first-second)*weight/1024;
                }
                layer=octave+scale15(residue-octave,tone);
            }
            i32 noise=0;
            if (noise_level) {
                // The input remains unquantized. Follow its envelope so the
                // added texture responds to the level of the sound.
                const i32 magnitude=input<0 ? -input : input;
                const i32 delta=magnitude-s.noise_env;
                const i32 rise=delta>0 ? delta : 0;
                const i32 fall=delta<0 ? -delta : 0;
                s.noise_env+=(rise+15)/16-(fall+511)/512;
                const u32 sample=static_cast<u32>(s.held+jitter);
                const i32 fine=static_cast<i32>(sample & (step-1u))-half_step;
                const i32 texture=fine+((sample & step) ? offset : -offset);
                // Remove the slow component so added residue reads as grit
                // and does not add a large bass or DC offset.
                s.noise_low+=(texture-s.noise_low)/8;
                const i32 env=s.noise_env>2047 ? 32767 : s.noise_env*16;
                const i32 grit=texture-s.noise_low;
                // Darker, rounded grit at low settings, gradually restoring
                // its bright edge as the noise control rises.
                s.noise_warm+=(grit-s.noise_warm)/8;
                s.noise_dark+=(s.noise_warm-s.noise_dark)/8;
                const i32 dark=s.noise_dark*4;
                const i32 colored=dark+gain(grit-dark,brightness);
                noise=gain(gain(colored,env),noise_gain)*3;
                // Limit the added layer relative to the input envelope, so high
                // settings change its character without overwhelming the sound.
                const i32 noise_limit=noiseLimit(s.noise_env);
                if (noise>noise_limit) noise=noise_limit;
                if (noise< -noise_limit) noise= -noise_limit;
                if (!input) noise=0;
            }
            // Recover some image level after cutting the body. Roll off
            // the top octave of the added signal only (~9.3 kHz at -3 dB).
            const i32 image=scale15(layer,alias_gain);
            const i32 added=s.held-input+3*image;
            s.air=added+((s.air-added)*5)/16;
            wet_l[n]=static_cast<opxy::i16>(saturate(input+s.air+noise));
        }
    }
    // Update the slow delay at the midpoint of each 512-frame interval.
    // Motion is below 0.005 samples per interval. Interpolate the audio
    // every frame and keep the faster Spread motion at full rate.
    static_assert(512%opxy::block_frames==0,"Motion update must align to a block");
    if (!(s.write & 511u)) {
        const u32 motion=((s.mod_phase+1300u*256u)>>15)&65535u;
        s.verb_motion=motion>32767u ? 65535u-motion : motion;
    }
    const u32 age=lengths[0]+(s.verb_motion >> 12);
    const i32 part=static_cast<i32>(s.verb_motion & 4095u);
    for (u32 n=0;n<opxy::block_frames;++n) {
        const u32 pos=s.write+n;
        const i32 mono=wet_l[n];
        i32 x[2]={mono,mono};
        // Both spatial sends share one 300 Hz low cut. The moving taps
        // are already filtered when they enter the reverb.
        s.space_sum+=11*(mono-s.space_sum/256);
        const i32 bass=s.space_sum/256;
        b.words[8192+pos]=mono-bass;
        if (spread) {
            u32 tri=(s.mod_phase >> 12)&65535u; if (tri>32767) tri=65535-tri;
            const u32 age1=380+(tri>>7), age2=690+((32767-tri)>>7);
            const i32 frac1=static_cast<i32>(tri & 127u);
            const i32 frac2=static_cast<i32>((32767-tri)&127u);
            const i32 a1=read<4>(b,pos,s.valid+n,age1), a2=read<4>(b,pos,s.valid+n,age2);
            const i32 tap1=a1+((read<4>(b,pos,s.valid+n,age1+1)-a1)*frac1)/128;
            const i32 tap2=a2+((read<4>(b,pos,s.valid+n,age2+1)-a2)*frac2)/128;
            x[0]=saturate(x[0]+gain(tap1,spread));
            x[1]=saturate(x[1]+gain(tap2,spread));
        }
        s.mod_phase+=1300;
        if (verb) {
            // Two short allpasses diffuse the input before the four-line network.
            i32 feed=(x[0]+x[1])/2-bass;
            const i32 first=read<5>(b,pos,s.reverb_valid+n,113)-feed/2;
            b.words[5*2048+pos]=saturate(feed+first/2);
            feed=read<6>(b,pos,s.reverb_valid+n,337)-first/2;
            b.words[6*2048+pos]=saturate(first+feed/2);
            // Only the first tap moves. Read the other three just once.
            const i32 near=read<0>(b,pos,s.reverb_valid+n,age);
            const i32 tap0=near+(read<0>(b,pos,s.reverb_valid+n,age+1)-near)*part/4096;
            const i32 tap1=read<1>(b,pos,s.reverb_valid+n,lengths[1]);
            const i32 tap2=read<2>(b,pos,s.reverb_valid+n,lengths[2]);
            const i32 tap3=read<3>(b,pos,s.reverb_valid+n,lengths[3]);
            // Listen before damping for clear early reflections. Only
            // the recirculating matrix sees the low-pass filters.
            const i32 diff03=tap0-tap3, diff12=tap1-tap2;
            const i32 r0=(diff03+diff12)/2, r1=(diff03-diff12)/2;
            i32* y=s.damp;
            y[0]+=(tap0-y[0])/4;
            y[1]+=(tap1-y[1])/4;
            y[2]+=(tap2-y[2])/4;
            y[3]+=(tap3-y[3])/4;
            const i32 sum01=y[0]+y[1], sum23=y[2]+y[3];
            const i32 diff01=y[0]-y[1], diff23=y[2]-y[3];
            feed/=2;
            b.words[pos]=saturate(feed+scale15((sum01+sum23)/2,feedback));
            b.words[2048+pos]=saturate(feed+scale15((diff01+diff23)/2,feedback));
            b.words[4096+pos]=saturate(feed+scale15((sum01-sum23)/2,feedback));
            b.words[6144+pos]=saturate(feed+scale15((diff01-diff23)/2,feedback));
            x[0]=saturate(x[0]+scale15(r0,verb)); x[1]=saturate(x[1]+scale15(r1,verb));
        }
        wet_l[n]=static_cast<opxy::i16>(x[0]);
        wet_r[n]=static_cast<opxy::i16>(x[1]);
    }
    // All rings start at zero and the block length divides their size.
    // The per-frame position cannot wrap before the end of this block.
    static_assert(2048%opxy::block_frames==0,"Delay ring must contain whole blocks");
    s.write=(s.write+opxy::block_frames)&mask;
    if (s.valid<2048) s.valid+=opxy::block_frames;
    if (alias && s.alias_valid<2048) s.alias_valid+=opxy::block_frames;
    if (verb && s.reverb_valid<2048) s.reverb_valid+=opxy::block_frames;
    // Even at zero Mix the delay histories above must advance.
    if (!wet) return;
    if (wet<=16384) {
        const i32 amount=wet==16384 ? 32767 : wet*2;
        // A 16-bit return times the 15-bit amount is exact in Q31.
        const i32 dry_gain=(32767-amount)*65536, wet_gain=amount*2;
        if (!dry_gain) {
            for (u32 n=0;n<opxy::block_frames;++n) {
                left[n]=wet_l[n]*wet_gain;
                right[n]=wet_r[n]*wet_gain;
            }
            return;
        }
        for (u32 n=0;n<opxy::block_frames;++n) {
            left[n]=opxy::q31::add(scaleQ31(left[n],dry_gain),wet_l[n]*wet_gain);
            right[n]=opxy::q31::add(scaleQ31(right[n],dry_gain),wet_r[n]*wet_gain);
        }
    } else {
        const i32 fade=(wet-16384)*131072;
        const i32 liftGain=opxy::q31::multiply(fade,429496730);
        for (u32 n=0;n<opxy::block_frames;++n) {
            // Subtract the same center signal from both returns. Using
            // the dry channels here would leave inverted stereo at Mix 200.
            const i32 input=centerSample(left[n],right[n]);
            const i32 removed=scaleQ31(input,fade);
            left[n]=isolate(input,wet_l[n],removed,liftGain);
            right[n]=isolate(input,wet_r[n],removed,liftGain);
        }
    }
}
}
