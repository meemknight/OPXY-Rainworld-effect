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
// Eight disjoint delay lines with a short workspace after each line.
// Every write is block aligned. The 80-word spacing offsets each line
// from the preceding line and leaves room for a 67-word read window.
constexpr u32 frames=opxy::block_frames;
constexpr u32 stride=2048+80;
constexpr u32 spreadBase=4*stride;
constexpr u32 firstBase=spreadBase+1024+160;
constexpr u32 secondBase=firstBase+256+80;
constexpr u32 aliasBase=secondBase+512+80;
constexpr u32 workBase=aliasBase+2048+80;
constexpr u32 phaseStep=1300;
static_assert(frames==64 && workBase+2*frames==buffer_words,"Delay layout");

/// Return a contiguous delay window. Age is at least the window length
/// and at most size minus that length. Delay reads never overlap writes.
/// Use a padded window only across wrap or the first audible block.
template<u32 count=frames+3>
__attribute__((noinline))
const i32* window(i32* line,u32 size,u32 write,u32 valid,u32 age,u32 extra=0) {
    static constexpr i32 silence[count]={};
    const u32 at=(write-age)&(size-1);
    if (valid>=age && at<=size-count) return line+at;
    if (valid+count<=age) return silence;
    i32* temp=line+size+extra;
    for (u32 n=0;n<count;++n)
        temp[n]=valid+n>=age ? line[(at+n)&(size-1)] : 0;
    return temp;
}

/// Fold the Spread phase into a triangle, in 1/128-sample units.
inline u32 triangle(u32 phase) {
    const u32 tri=(phase>>12)&65535u;
    return tri>32767u ? 65535u-tri : tri;
}

/// Build the mono send, preserving the original 300 Hz low cut.
__attribute__((noinline))
void highpass(i32& sum,i32* out,i32* bass,const opxy::i16* mono) {
    i32 low=sum;
    for (u32 n=0;n<frames;++n) {
        low+=11*(mono[n]-low/256);
        bass[n]=low/256;
        out[n]=mono[n]-bass[n];
    }
    sum=low;
}

/// Slide both fractional taps together. Sample their position near the
/// midpoint of each 16-frame span, interpolating the audio on every frame.
__attribute__((noinline))
void widen(State& s,i32* line,opxy::i16* left,opxy::i16* right,i32 spread) {
    constexpr i32 chunk=16;
    static_assert(frames%chunk==0,"Spread requires whole groups");
    const u32 start=triangle(s.mod_phase)>>7;
    // Each head crosses at most one sample boundary per block. Leave room
    // for that step in either direction and the preceding interpolation tap.
    const i32* a=window(line,1024,s.write,s.valid,382+start)+2;
    const i32* b=window(line,1024,s.write,s.valid,947-start,80)+2;
    u32 phase=s.mod_phase+phaseStep*((chunk-1)/2);
    for (i32 j=0;j<static_cast<i32>(frames);j+=chunk) {
        const u32 tri=triangle(phase);
        const i32 step=static_cast<i32>(tri>>7)-static_cast<i32>(start);
        const i32 frac=static_cast<i32>(tri&127u);
        const i32* p=a+j-step;
        const i32* q=b+j+step;
        for (i32 k=0;k<chunk;++k) {
            const i32 n=j+k;
            const i32 l=p[k]+((p[k-1]-p[k])*frac)/128;
            const i32 r=q[k]+((q[k-1]-q[k])*(127-frac))/128;
            const i32 mono=left[n];
            left[n]=saturate(mono+gain(l,spread));
            right[n]=saturate(mono+gain(r,spread));
        }
        phase+=phaseStep*chunk;
    }
}

/// Diffuse the stereo sum through the original 113 and 337 sample taps.
/// Reuse the bass buffer for the four-line network's mono input.
__attribute__((noinline))
void diffuse(State& s,i32* words,const opxy::i16* left,const opxy::i16* right,i32* bass) {
    i32* a=words+firstBase;
    i32* b=words+secondBase;
    const i32* first=window(a,256,s.write,s.reverb_valid,113);
    const i32* second=window(b,512,s.write,s.reverb_valid,337);
    a+=s.write&255u;
    b+=s.write&511u;
    for (u32 n=0;n<frames;++n) {
        const i32 x=(left[n]+right[n])/2-bass[n];
        const i32 y=first[n]-x/2;
        a[n]=saturate(x+y/2);
        const i32 z=second[n]-y/2;
        b[n]=saturate(y+z/2);
        bass[n]=z/2;
    }
}

/// Damp a pair of Q15 taps at once. The original filter retains 3/4 of
/// its state per frame, so two frames retain 9/16. Blend the pair's
/// average with weight 7/16, truncating towards zero for a quiet tail.
inline i32 dampPair(i32 previous,const i32* taps) {
    return previous+((taps[0]+taps[1]-2*previous)*7)/32;
}

/// Feed a pair of frames back into all four delay lines. Only the feedback
/// is shared. Each frame keeps its own full-rate input from the diffusers.
__attribute__((noinline))
void feedbackPairs(State& s,i32* words,const i32* feed,const i32* a,
                   const i32* b,const i32* c,const i32* d,i32 feedback) {
    i32 y0=s.damp[0],y1=s.damp[1],y2=s.damp[2],y3=s.damp[3];
    i32* dst=words+s.write;
    for (u32 i=0;i<frames/2;++i) {
        const u32 n=i*2;
        y0=dampPair(y0,a+n);
        y1=dampPair(y1,b+n);
        y2=dampPair(y2,c+n);
        y3=dampPair(y3,d+n);
        const i32 sum01=y0+y1, sum23=y2+y3;
        const i32 diff01=y0-y1, diff23=y2-y3;
        const i32 f=feed[n],g=feed[n+1];
        const i32 x0=scale15((sum01+sum23)/2,feedback);
        dst[n]=saturate(f+x0);
        dst[n+1]=saturate(g+x0);
        const i32 x1=scale15((diff01+diff23)/2,feedback);
        dst[n+stride]=saturate(f+x1);
        dst[n+1+stride]=saturate(g+x1);
        const i32 x2=scale15((sum01-sum23)/2,feedback);
        dst[n+2*stride]=saturate(f+x2);
        dst[n+1+2*stride]=saturate(g+x2);
        const i32 x3=scale15((diff01-diff23)/2,feedback);
        dst[n+3*stride]=saturate(f+x3);
        dst[n+1+3*stride]=saturate(g+x3);
    }
    s.damp[0]=y0; s.damp[1]=y1; s.damp[2]=y2; s.damp[3]=y3;
}

/// Read all four delay lines before updating the network. The first
/// line moves, so cache its interpolated samples for the feedback pass.
__attribute__((noinline))
void tank(State& s,i32* words,opxy::i16* left,opxy::i16* right,const i32* feed,i32 feedback,i32 verb) {
    const u32 age=lengths[0]+(s.verb_motion>>12);
    const i32 frac=static_cast<i32>(s.verb_motion&4095u);
    const i32* a=window(words,2048,s.write,s.reverb_valid,age+1);
    const i32* b=window(words+stride,2048,s.write,s.reverb_valid,lengths[1]);
    const i32* c=window(words+2*stride,2048,s.write,s.reverb_valid,lengths[2]);
    const i32* d=window(words+3*stride,2048,s.write,s.reverb_valid,lengths[3]);
    i32* moving=words+workBase+frames;
    for (u32 n=0;n<frames;++n) {
        const i32 tap0=a[n+1]+(a[n]-a[n+1])*frac/4096;
        moving[n]=tap0;
        const i32 diff03=tap0-d[n],diff12=b[n]-c[n];
        const i32 r0=(diff03+diff12)/2, r1=(diff03-diff12)/2;
        left[n]=saturate(left[n]+scale15(r0,verb));
        right[n]=saturate(right[n]+scale15(r1,verb));
    }
    feedbackPairs(s,words,feed,moving,b,c,d,feedback);
}

/// Prepare the unquantized mono source in Q15 and the Noise level for
/// each pair. The follower sees both magnitudes, even for one-frame hits.
/// Store gain and limit in the two halves of the shared 64-word workspace.
__attribute__((noinline))
void prepareNoise(i32& envelope,const i32* left,const i32* right,opxy::i16* mono,i32* work) {
    i32 level=envelope;
    for (u32 i=0;i<frames/2;++i) {
        const u32 n=2*i;
        const i32 a=centerSample(left[n],right[n])/65536;
        const i32 b=centerSample(left[n+1],right[n+1])/65536;
        mono[n]=static_cast<opxy::i16>(a);
        mono[n+1]=static_cast<opxy::i16>(b);
        const i32 magnitude=((a<0 ? -a : a)+(b<0 ? -b : b)+1)/2;
        const i32 delta=magnitude-level;
        // Double the per-update rates to keep the attack and release times.
        level+=delta>0 ? (delta+7)/8 : (delta-255)/256;
        work[i]=level>2047 ? 32767 : level*16;
        work[i+frames/2]=noiseLimit(level);
    }
    envelope=level;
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
    i32* work=b.words+workBase;
    if (noise_level) prepareNoise(s.noise_env,left,right,wet_l,work);
    // At full Rate the input is held for exactly one sample. Wait for
    // the high-cut filter to empty before skipping the degradation stage.
    if (!alias && !noise_level && rate_inc==65536u && !s.air) {
        s.phase_alias=(s.phase_alias+opxy::block_frames*tick)&65535u;
        for (u32 n=0;n<opxy::block_frames;++n)
            wet_l[n]=static_cast<opxy::i16>(centerSample(left[n],right[n])/65536);
        s.held=wet_l[opxy::block_frames-1];
    } else {
        // The aligned write cursor stays within one half of the ring.
        // Each octave head advances by 32 samples over 64 output frames.
        constexpr u32 headSize=frames/2+1;
        const bool octaveOn=alias && tone<32767;
        i32* line=b.words+aliasBase;
        const i32* headA=octaveOn
            ? window<headSize>(line,2048,s.write,s.alias_valid,64+(s.write>>1)) : nullptr;
        const i32* headB=octaveOn
            ? window<headSize>(line,2048,s.write,s.alias_valid,64+((s.write^1024u)>>1),40) : nullptr;
        const i32 direction=s.write<1024u ? 1 : -1;
        i32 weight=static_cast<i32>(s.write<1024u ? s.write : 2047u-s.write);
        i32* out=line+s.write;
        i32 held=s.held, aliasHeld=s.alias_hold, lowPass=s.alias_low, body=s.body_sum, air=s.air;
        u32 ratePhase=s.phase_rate, aliasPhase=s.phase_alias;
        // Specialize the common paths once per block. Keep one loop body
        // so the general path has identical filter and clock behavior.
        auto render=[&](bool changeRate,bool withNoise,bool withAlias,bool useOctave)
                        __attribute__((always_inline)) {
            for (u32 n=0;n<opxy::block_frames;++n) {
                const i32 input=withNoise ? wet_l[n] : centerSample(left[n],right[n])/65536;
                bool rate_tick=true;
                if (changeRate) {
                    ratePhase+=rate_inc; rate_tick=ratePhase>=65536;
                    ratePhase&=65535u;
                }
                aliasPhase+=tick; bool alias_tick=aliasPhase>=65536;
                aliasPhase&=65535u;
                if (rate_tick) held=input;
                if (withAlias && alias_tick) aliasHeld=input;
                // Dither only the texture, using a separate random stream.
                const i32 jitter=withNoise ? static_cast<i32>(random_word(s.noise_rng)>>(32u-noise_shift))
                                                -half_step : 0;
                i32 layer=0;
                if (withAlias) {
                    // Low pass follows the held signal. Its high-frequency residue is
                    // a colored artifact layer, not a mathematically isolated alias.
                    lowPass+=scale15(aliasHeld-lowPass,tracking);
                    // Reject the note before pitching the residue down. A second
                    // pole at 1.46 kHz keeps low keys out of the octave layer.
                    const i32 high=aliasHeld-lowPass;
                    body+=3*(high-body/16);
                    const i32 residue=saturate(high-body/16);
                    // Two overlapping delay heads traverse the alias residue at half
                    // speed. Crossfading the heads hides their resets. This shifts the
                    // alias layer down an octave without changing the dry source.
                    out[n]=residue;
                    i32 octave=0;
                    if (useOctave) {
                        const u32 index=(n+1)>>1;
                        const i32 first=headA[index],second=headB[index];
                        octave=second+(first-second)*weight/1024;
                        weight+=direction;
                    }
                    layer=octave+scale15(residue-octave,tone);
                }
                i32 noise=0;
                if (withNoise) {
                    // Grain, filtering and the silence gate still run every frame.
                    const u32 sample=static_cast<u32>(held+jitter);
                    const i32 fine=static_cast<i32>(sample & (step-1u))-half_step;
                    const i32 texture=fine+((sample & step) ? offset : -offset);
                    // Remove the slow component so added residue reads as grit
                    // and does not add a large bass or DC offset.
                    s.noise_low+=(texture-s.noise_low)/8;
                    const i32 env=work[n/2];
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
                    const i32 noise_limit=work[frames/2+n/2];
                    if (noise>noise_limit) noise=noise_limit;
                    if (noise< -noise_limit) noise= -noise_limit;
                    if (!input) noise=0;
                }
                // Recover some image level after cutting the body. Roll off
                // the top octave of the added signal only (~9.3 kHz at -3 dB).
                const i32 image=scale15(layer,alias_gain);
                const i32 added=held-input+3*image;
                air=added+((air-added)*5)/16;
                wet_l[n]=static_cast<opxy::i16>(saturate(input+air+noise));
            }
        };
        if (octaveOn && !noise_level && rate_inc==65536u) {
            render(false,false,true,true);
        } else if (octaveOn && noise_level) {
            render(true,true,true,true);
        } else {
            render(true,noise_level!=0,alias!=0,octaveOn);
        }
        s.held=held; s.alias_hold=aliasHeld; s.alias_low=lowPass; s.body_sum=body; s.air=air;
        s.phase_rate=ratePhase; s.phase_alias=aliasPhase;
    }
    // Update the slow delay at the midpoint of each 512-frame interval.
    // Motion is below 0.005 samples per interval. Interpolate the audio
    // every frame, independently of the Spread timing.
    static_assert(512%opxy::block_frames==0,"Motion update must align to a block");
    if (!(s.write & 511u)) {
        const u32 motion=((s.mod_phase+phaseStep*256u)>>15)&65535u;
        s.verb_motion=motion>32767u ? 65535u-motion : motion;
    }
    i32* send=b.words+spreadBase;
    highpass(s.space_sum,send+(s.write&1023u),work,wet_l);
    if (spread) widen(s,send,wet_l,wet_r,spread);
    else for (u32 n=0;n<frames;++n) wet_r[n]=wet_l[n];
    s.mod_phase+=phaseStep*frames;
    if (verb) {
        diffuse(s,b.words,wet_l,wet_r,work);
        tank(s,b.words,wet_l,wet_r,work,feedback,verb);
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
