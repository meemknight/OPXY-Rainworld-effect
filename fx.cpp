#include "core.h"
#include <opxy/hardware/Facts.hpp>
#include <opxy/math/Q15.hpp>
#include <opxy/math/Q31.hpp>
#include <opxy_generated/rainworld/parameters.hpp>

namespace rainworld {
namespace {
using opxy::i32; using opxy::u32;
const u32 mask = 2047;
const u32 lengths[4] = {1499, 1601, 1747, 1867};
using opxy::q15::saturate;
static_assert((-1 >> 1)==-1, "The DSP requires arithmetic right shifts");
/// Apply Q15 gain after halving the input for headroom in the spread path.
i32 gain(i32 x, i32 g) { return ((x>>1)*g+8192)>>14; }
/// For Q15 differences with gain <= 1, or one Q15 sample with gain <= 1.5.
/// These products fit i32. Keep gain() for the wider noise and spread paths.
i32 scale15(i32 x, i32 g) { return (x*g)/32768; }
/// Move once per audio block toward a Q15 target in 0..32768, including exact unity.
i32 smoothTarget(i32& value, i32 target, bool ready) {
    const i32 delta=target-value;
    const i32 step=delta/8;
    if (!ready) value=target;
    else if (delta) value+=step ? step : (delta>0 ? 1 : -1);
    return value;
}
/// Retain 15-bit truncation for ordinary normalized controls.
i32 smooth(i32& value, opxy::parameters::NormalizedValue input, bool ready) {
    return smoothTarget(value,input.toQ31()/65536,ready);
}
u32 random_word(u32& seed) {
    seed=1664525u*seed+1013904223u;
    return seed;
}
/// One alias-clock increment per 64-frame block, in Q16 cycles/sample.
/// Preserve the original pitch motion of up to 0.25% within 2..14 kHz.
inline u32 driftClock(State& s, u32 nominal) {
    // Keep the original random slopes, each lasting 256 blocks (~372 ms).
    if (!s.drift_blocks) {
        const i32 target=static_cast<i32>(random_word(s.drift_rng)>>16)-32768;
        s.drift_step=(target-s.drift)/256;
        s.drift_blocks=256;
    }
    --s.drift_blocks;
    s.drift+=s.drift_step;
    constexpr u32 fs=opxy::hardware::kSampleRate;
    constexpr i32 lo=2000*65536/fs, hi=14000*65536/fs;
    const i32 center=static_cast<i32>(nominal);
    i32 depth=static_cast<i32>(nominal/400u);
    if (depth>center-lo) depth=center-lo;
    if (depth>hi-center) depth=hi-center;
    return static_cast<u32>(center+depth*s.drift/32768);
}
/// Exact floor(envelope/5) for 0..32768, without a division per sample.
/// The approximation to 1/5 adds at most 0.025 to the quotient, while
/// a nonintegral quotient is always at least 0.2 below the next integer.
i32 noiseLimit(i32 envelope) {
    return static_cast<i32>((static_cast<u32>(envelope)*52429u)>>18);
}
/// Floor of the stereo Q31 mean, including the carry when both words are odd.
inline i32 centerSample(i32 left, i32 right) {
    return (left & right)+((left ^ right)>>1);
}
/// Interpolate two Q31 samples at a Q14 gain in 0..16384. Blend their
/// signed high words and unsigned low words separately with 32-bit products.
/// The low result stays in 0..65535 and equal inputs pass exactly.
inline i32 blend(i32 dry, i32 processed, i32 amount) {
    const i32 dryLow=dry & 65535;
    const i32 wetLow=processed & 65535;
    const i32 low=dryLow-((dryLow*amount)>>14)+((wetLow*amount)>>14);
    const i32 high=(dry>>16)*(65536-4*amount)+(processed>>16)*(4*amount);
    return high+low;
}
// Seven 256-word rings, one full-rate reflection line, one full-rate
// octave line and two 64-word scratch blocks (grain and octave).
constexpr u32 frames=opxy::block_frames;
constexpr u32 scale=8;
constexpr u32 sz=2048/scale;
constexpr u32 smask=sz-1;
constexpr u32 aliasBase=7*sz+2048;
constexpr u32 workBase=aliasBase+2048;
constexpr u32 phaseStep=1300;
static_assert(frames==64 && workBase+2*frames==buffer_words,"Delay layout");

/// Half-speed reads start on a 32-word boundary. The first 32 samples
/// are always contiguous and either all written or all silent. Check the
/// final sample separately because it may cross the wrap or start boundary.
struct Head {
    const i32* block;
    i32 last;
};
/// Read a half-speed tap aged 64..1056 frames. Positions are block-aligned,
/// and both ages are multiples of 32. Never read unprimed scratch words.
inline Head readHead(const i32* line,u32 write,u32 valid,u32 age) {
    constexpr u32 count=frames/2;
    static constexpr i32 silence[count]={};
    const u32 at=(write-age)&mask;
    return {valid>=age ? line+at : silence, valid+count>=age ? line[(at+count)&mask] : 0};
}

/// Each half-speed head advances once per pair. Consecutive odd/even
/// samples share both reads and differ by exactly one crossfade step.
__attribute__((noinline))
void octaveLayer(const State& s,const i32* line,i32* __restrict__ octave) {
    const u32 write=s.write;
    const Head first=readHead(line,write,s.alias_valid,64+(write>>1));
    const Head second=readHead(line,write,s.alias_valid,64+((write^1024u)>>1));
    const i32* a=first.block;
    const i32* b=second.block;
    const i32 step=write<1024u ? 1 : -1;
    i32 weight=static_cast<i32>(write<1024u ? write : 2047u-write);
    octave[0]=b[0]+(((a[0]-b[0])*weight+512)>>10);
    weight+=step;
    for (u32 i=1;i<frames/2;++i) {
        const i32 delta=a[i]-b[i];
        const i32 sum=delta*weight+512;
        octave[2*i-1]=b[i]+(sum>>10);
        octave[2*i]=b[i]+((sum+delta*step)>>10);
        weight+=step*2;
    }
    octave[frames-1]=second.last+(((first.last-second.last)*weight+512)>>10);
}

/// Shape the mono wet block at 22.05 kHz. Average each adjacent pair before
/// the curve, then interpolate only the saturated return. The unshaped
/// component keeps its full bandwidth. Amount is 1..32767 in Q15.
inline void tapeBlock(State& s, opxy::i16* samples, i32 amount) {
    const i32 drive=8192+(amount>>1); // Q10, 8..24 times the input.
    const i32 direct=32768-((5*amount)>>3);
    const i32 trim=5243-((2294*amount)>>15);
    const i32 send=(amount*trim+32768)>>16; // Half gain for interpolation.
    i32 previous=s.tape_out;
    for (u32 n=0;n<frames;n+=2) {
        const i32 a=samples[n], b=samples[n+1];
        const i32 y=saturate(((a+b)*drive+1024)>>11);
        // y - y*abs(y)/2 has a horizontal tangent at both limits.
        const i32 magnitude=y<0 ? -y : y;
        const i32 rounded=(y*(65536-magnitude)+32768)>>16;
        const i32 now=rounded*send;
        // A quarter and three quarters between pair centers, one frame late.
        const i32 delta=(now-previous)>>1;
        samples[n]=static_cast<opxy::i16>((a*direct+2*previous+delta+16384)>>15);
        samples[n+1]=static_cast<opxy::i16>((b*direct+2*now-delta+16384)>>15);
        previous=now;
    }
    s.tape_out=previous;
}

/// Fold the Spread phase into a triangle, in 1/128-sample units.
inline u32 triangle(u32 phase) {
    const u32 tri=(phase>>12)&65535u;
    return tri>32767u ? 65535u-tri : tri;
}

// One low-rate block for both stereo effects. Return only the delayed
// signal, so the center and the dry signal stay at the original rate.
/// Read a tap aged 1..255 samples at one eighth rate. Treat unwritten history as zero.
inline i32 back(const i32* p,u32 w,u32 valid,u32 age) {
    return valid>=age ? p[(w-age)&smask] : 0;
}
/// Interpolate a tap with a 0..4095 fraction and an integer age below 255.
inline i32 del(const i32* p,u32 w,u32 valid,u32 age,u32 fraction) {
    const i32 x=back(p,w,valid,age);
    const i32 y=back(p,w,valid,age+1);
    return x+((y-x)*static_cast<i32>(fraction)>>12);
}
/// Average eight mono samples. The 73/256 high-pass coefficient and 5/16
/// difference term compensate for the lower spatial bandwidth.
/// The filter state and previous average persist between 64-frame calls.
inline i32 sendSample(const opxy::i16* src,i32& low,i32& prev) {
    const i32 center=(src[0]+src[1]+src[2]+src[3]+src[4]+src[5]+src[6]+src[7]+4)>>3;
    low+=73*(center-low/256);
    const i32 x=center-low/256+(((center-prev)*5)>>4);
    prev=center;
    return x;
}

/// Render a stereo block in place. The seven 256-word rings run at 5512.5 Hz.
/// The two early reflections share one full-rate, 2048-word ring. Both reads
/// occur before the corresponding write, including the oldest sample.
__attribute__((noinline))
void space(State& s,i32* words,opxy::i16* left,opxy::i16* right,i32 spread,i32 verb,i32 feedback) {
    const u32 start=s.write/scale;
    if (!spread && !verb && !s.lastL && !s.lastR) {
        // Keep Spread primed for automation while the entire return is off.
        i32* history=words+4*sz+start;
        i32 low=s.space_sum,prev=s.prev;
        for (u32 i=0;i<frames/scale;++i)
            history[i]=sendSample(left+i*scale,low,prev);
        for (u32 n=0;n<frames;++n) right[n]=left[n];
        s.space_sum=low;
        s.prev=prev;
        s.prevHi=left[frames-1];
        s.mod_phase+=phaseStep*frames;
        return;
    }
    i32* high=words+7*sz;
    static constexpr i32 quiet[64]={};
    const i32* ha=s.reverb_valid>=1920 ? high+((s.write-1920u)&mask) : quiet;
    const i32* hb=s.reverb_valid>=2048 ? high+s.write : quiet;
    high+=s.write;
    // Differentiate the source once at 44.1 kHz. Return two short,
    // opposite-polarity reflections above the late field's bandwidth.
    // The top quarter of smoothed Spread moves the room farther back.
    // Soften bright reflections by up to 25% and feed up to 12.5% more
    // into the diffuse field. Keep the direct taps and decay unchanged.
    const i32 distance=s.spread>24576 ? s.spread-24576 : 0;
    const i32 early=((verb-scale15(verb,distance))*5)>>4;
    const i32 diffuse=16384+(distance>>2);
    i32 prior=s.prevHi;
    const u32 valid=s.valid/scale,ready=s.reverb_valid/scale;
    u32 phase=s.mod_phase;
    const u32 tap=(lengths[0]*4096+s.verb_motion)/scale;
    i32 low=s.space_sum;
    i32 prev=s.prev;
    // Grain and octave have been consumed. Reuse 16 of their scratch
    // words to separate the feedback loop from the full-rate stereo loop.
    i32* delay=words+workBase;
    i32 y0=s.damp[0],y1=s.damp[1],y2=s.damp[2],y3=s.damp[3];
    for(u32 i=0;i<frames/scale;++i) {
        const u32 w=start+i,n=i*scale;
        const i32 x=sendSample(left+n,low,prev);
        i32* history=words+4*sz;
        history[w]=x;
        i32 a=0,b=0;
        if(spread) {
            const u32 tri=triangle(phase);
            const u32 ta=(379*4096+tri*32)/scale,tb=(689*4096+(32767-tri)*32)/scale;
            a=gain(del(history,w,valid+i,ta>>12,ta&4095),spread);
            b=gain(del(history,w,valid+i,tb>>12,tb&4095),spread);
        }
        phase+=phaseStep*scale;
        if(verb) {
            const i32 feed=x+((a+b)>>1);
            const i32 p=back(words+5*sz,w,ready+i,113/scale)-feed/2;
            words[5*sz+w]=saturate(feed+p/2);
            const i32 q=back(words+6*sz,w,ready+i,337/scale)-p/2;
            words[6*sz+w]=saturate(p+q/2);
            // |q| < 90000 and diffuse <= 18431. Truncate toward zero as
            // in the original q/2 when Spread is at or below 75%.
            const i32 f=(q*diffuse)/32768;
            const i32 t0=del(words,w,ready+i,tap>>12,tap&4095);
            const i32 t1=back(words+sz,w,ready+i,1601/scale);
            const i32 t2=back(words+2*sz,w,ready+i,1747/scale);
            const i32 t3=back(words+3*sz,w,ready+i,1867/scale);
            a+=((((t0-t3)+(t1-t2))>>1)*verb+16384)>>15;
            b+=((((t0-t3)-(t1-t2))>>1)*verb+16384)>>15;
            // A 7/8 step at the reduced rate. Round the small remainder so even
            // a one-count difference can settle completely at silence.
            y0=t0+((y0-t0+4)>>3);
            y1=t1+((y1-t1+4)>>3);
            y2=t2+((y2-t2+4)>>3);
            y3=t3+((y3-t3+4)>>3);
            const i32 s01=y0+y1,s23=y2+y3,d01=y0-y1,d23=y2-y3;
            words[w]=saturate(f+scale15((s01+s23)/2,feedback));
            words[sz+w]=saturate(f+scale15((d01+d23)/2,feedback));
            words[2*sz+w]=saturate(f+scale15((s01-s23)/2,feedback));
            words[3*sz+w]=saturate(f+scale15((d01-d23)/2,feedback));
        }
        delay[2*i]=a;
        delay[2*i+1]=b;
    }
    // Keep eight times the level in the accumulators. Adding one slope
    // per frame reaches the next tap exactly, including negative ramps.
    i32 lastL=s.lastL,lastR=s.lastR;
    for (u32 i=0;i<frames/scale;++i) {
        const u32 n=i*scale;
        const i32 a=delay[2*i],b=delay[2*i+1];
        const i32 dl=a-lastL, dr=b-lastR;
        i32 l=lastL*8,r=lastR*8;
        for(u32 j=0;j<scale;++j) {
            l+=dl;
            r+=dr;
            const i32 m=left[n+j];
            left[n+j]=saturate(m+(l>>3)+ha[n+j]);
            right[n+j]=saturate(m+(r>>3)-hb[n+j]);
            high[n+j]=((m-prior)*early+16384)>>15;
            prior=m;
        }
        lastL=a;lastR=b;
    }
    s.prevHi=prior; s.prev=prev; s.lastL=lastL;s.lastR=lastR;
    s.damp[0]=y0;s.damp[1]=y1;s.damp[2]=y2;s.damp[3]=y3;
    s.space_sum=low;
    s.mod_phase=phase;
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
    // Split Noise into texture (0..100) and post-limiter trim (100..200).
    // Correct the rounded Q31 midpoint when doubling the lower half so
    // the original 0..100 settings retain their exact quantizer steps.
    const i32 word=controls.noise().toQ31();
    const i32 position=(word-(word>0x20000000))>>15;
    // Both endpoints are silent. Jumping straight between them must not
    // open the grain gate while the two controls ramp in opposite directions.
    const bool muted=!s.noise || !s.noise_trim;
    const bool ramp=s.ready && !(muted && (!position || position==65535));
    const i32 grain=smoothTarget(s.noise,position<32768 ? position : 32767,ramp);
    const i32 trim=smoothTarget(s.noise_trim,position<32768 ? 32768 : 65535-position,ramp);
    const i32 noise_level=trim ? grain : 0;
    const i32 tape=smooth(s.tape,controls.tape(),s.ready);
    const i32 spread=smooth(s.spread,controls.spread(),s.ready);
    const i32 verb=smooth(s.reverb,controls.reverb(),s.ready);
    s.ready=1;
    constexpr u32 sample_rate=opxy::hardware::kSampleRate;
    const u32 clock_hz=2000u+static_cast<u32>(clock)*12000u/32767u;
    const u32 alias_inc=clock_hz*65536u/sample_rate;
    const u32 tick=driftClock(s,alias_inc);
    const i32 tracking=static_cast<i32>(alias_inc/3u);
    const i32 feedback=22000+gain(9700,verb);
    const i32 nominal=alias+gain(alias,clock/2);
    const i32 alias_gain=nominal-((nominal*s.alias_trim)>>15);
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
        s.alias_trim=0;
        s.alias_low=s.body_sum=0;
    }
    if (!noise_level) {
        s.lastGrain=s.noise_env=s.noise_low=s.noise_warm=s.noise_dark=0;
    }
    if (!verb) {
        s.reverb_valid=0;
        for (u32 k=0;k<4;++k) s.damp[k]=0;
    }
    // Fold down the wet input only. Stage the mono texture in wet_l,
    // then create a stereo return with Spread and the reverb matrix.
    opxy::i16 wet_l[opxy::block_frames], wet_r[opxy::block_frames];
    i32* work=b.words+workBase;
    if(noise_level) {
        i32 low=s.noise_low,warm=s.noise_warm,dark=s.noise_dark,level=s.noise_env;
        u32 seed=s.noise_rng;
        // The envelope sees every input. Grain runs once per pair on the
        // first sample. Gate silent samples in the main loop.
        i32 old=s.lastGrain;
        for(u32 i=0;i<frames/2;++i) {
            const u32 n=i*2;
            const i32 a=centerSample(left[n],right[n])>>16;
            const i32 b=centerSample(left[n+1],right[n+1])>>16;
            wet_l[n]=a; wet_l[n+1]=b;
            const i32 delta=(((a<0?-a:a)+(b<0?-b:b)+1)>>1)-level;
            level+=delta>0 ? ((delta+7)>>3) : (delta>>8);
            const i32 jitter=static_cast<i32>(random_word(seed)>>(32u-noise_shift))-half_step;
            const u32 sample=static_cast<u32>(a+jitter);
            const i32 fine=static_cast<i32>(sample & (step-1u))-half_step;
            const i32 texture=fine+((sample & step) ? offset : -offset);
            low+=((texture-low+2)>>2);
            const i32 grit=texture-low;
            warm+=((grit-warm+2)>>2);
            dark+=((warm-dark+2)>>2);
            const i32 color=dark*3+gain(grit-dark*3,brightness);
            const i32 env=level>2047 ? 32767 : level*16;
            const i32 limit=noiseLimit(level);
            i32 noise=gain(gain(color,env),noise_gain)*3;
            if (noise>limit) noise=limit;
            if (noise< -limit) noise= -limit;
            // Attenuate only the bounded grain, before expanding the pair.
            noise=(noise*trim+16384)>>15;
            // Interpolate the warm grain. Above 50, gradually decorrelate
            // the pair with an unused bit of the dither word so the bright
            // texture extends past 11 kHz without doubling the filter work.
            const i32 middle=(old+noise)>>1;
            const i32 edge=(seed & 0x8000u) ? -noise : noise;
            work[n]=middle+(((edge-middle)*brightness+16384)>>15);
            work[n+1]=noise;old=noise;
        }
        s.lastGrain=old;s.noise_env=level;s.noise_low=low;s.noise_warm=warm;s.noise_dark=dark;s.noise_rng=seed;
    }
    // Let the high-cut filter empty before skipping the texture stage.
    if (!alias && !noise_level && !s.air) {
        s.phase_alias=(s.phase_alias+opxy::block_frames*tick)&65535u;
        for (u32 n=0;n<opxy::block_frames;++n)
            wet_l[n]=static_cast<opxy::i16>(centerSample(left[n],right[n])>>16);
    } else {
        const bool octaveOn=alias && tone<32767;
        i32* line=b.words+aliasBase;
        i32* shifted=work+frames;
        if (octaveOn) octaveLayer(s,line,shifted);
        i32* out=line+s.write;
        i32 aliasHeld=s.alias_hold, lowPass=s.alias_low, body=s.body_sum, air=s.air;
        // Use the high half of the wrapping phase word. An unsigned
        // carry selects exactly the same input frame as the Q16 clock.
        u32 aliasPhase=s.phase_alias<<16;
        const u32 stepPhase=tick<<16;
        // Specialize the common paths once per block. Keep one loop body
        // so the general path has identical filter and clock behavior.
        auto render=[&](bool withNoise,bool withAlias,bool useOctave)
                        __attribute__((always_inline)) {
            for (u32 n=0;n<opxy::block_frames;++n) {
                const i32 input=withNoise ? wet_l[n] : (centerSample(left[n],right[n])>>16);
                aliasPhase+=stepPhase;
                const bool alias_tick=aliasPhase<stepPhase;
                if (withAlias && alias_tick) aliasHeld=input;
                i32 layer=0;
                if (withAlias) {
                    // Low pass follows the held signal. Its high-frequency residue is
                    // a colored artifact layer, not a mathematically isolated alias.
                    lowPass+=((aliasHeld-lowPass)*tracking+16384)>>15;
                    // Reject the note before pitching the residue down. A second
                    // pole at 1.46 kHz keeps low keys out of the octave layer.
                    const i32 high=aliasHeld-lowPass;
                    body+=3*(high-(body>>4));
                    const i32 residue=saturate(high-(body>>4));
                    // Two overlapping delay heads traverse the alias residue at half
                    // speed. Crossfading the heads hides their resets. This shifts the
                    // alias layer down an octave without changing the dry source.
                    out[n]=residue;
                    const i32 octave=useOctave ? shifted[n] : 0;
                    layer=octave+(((residue-octave)*tone+16384)>>15);
                }
                const i32 noise=(withNoise && input) ? work[n] : 0;
                // Recover some image level after cutting the body. Roll off
                // the top octave of the added signal only (~9.3 kHz at -3 dB).
                const i32 image=((layer*alias_gain+16384)>>15);
                // Combine the 3x image gain with the 11/16 filter term.
                air=(5*air+33*image+8)>>4;
                wet_l[n]=static_cast<opxy::i16>(saturate(input+air+noise));
            }
        };
        if (octaveOn) {
            if (noise_level) render(true,true,true);
            else render(false,true,true);
        } else if (alias) {
            if (noise_level) render(true,true,false);
            else render(false,true,false);
        } else {
            render(noise_level!=0,false,false);
        }
        if (alias) {
            // Inspect 16 rotating samples of the mono sum. Over 21/32 of
            // full scale, reduce the next block's added alias by up to 7/8.
            // Release by 1/256 per block (about 0.37 s) down to exact zero.
            i32 peak=0;
            for (u32 n=(s.write>>6)&3u;n<frames;n+=4) {
                const i32 value=wet_l[n];
                const i32 magnitude=value<0 ? -value : value;
                if (magnitude>peak) peak=magnitude;
            }
            if (peak>21504) {
                const i32 proposed=s.alias_trim+((peak-21504)>>1);
                s.alias_trim=proposed>28672 ? 28672 : proposed;
            } else if (s.alias_trim) {
                s.alias_trim-=(s.alias_trim+255)>>8;
            }
        }
        s.alias_hold=aliasHeld; s.alias_low=lowPass; s.body_sum=body; s.air=air;
        s.phase_alias=aliasPhase>>16;
    }
    if (tape) tapeBlock(s,wet_l,tape);
    else s.tape_out=0;
    // Update the slow delay at the midpoint of each 512-frame interval.
    // Motion is below 0.005 samples per interval. Interpolate each
    // low-rate delay tap independently of Spread.
    static_assert(512%opxy::block_frames==0,"Motion update must align to a block");
    if (!(s.write & 511u)) {
        const u32 motion=((s.mod_phase+phaseStep*256u)>>15)&65535u;
        s.verb_motion=motion>32767u ? 65535u-motion : motion;
    }
    // Leave the dry level, room decay and modulation depth alone. Apply
    // up to half the trim to the spatial return, fading it out with Alias.
    const i32 returnTrim=((alias<16384 ? alias : 16384)*s.alias_trim)>>15;
    const i32 spreadLevel=spread-((spread*returnTrim)>>15);
    const i32 verbLevel=verb-((verb*returnTrim)>>15);
    space(s,b.words,wet_l,wet_r,spreadLevel,verbLevel,feedback);
    // All rings start at zero and the block length divides their size.
    // The per-frame position cannot wrap before the end of this block.
    static_assert(2048%opxy::block_frames==0,"Delay ring must contain whole blocks");
    s.write=(s.write+opxy::block_frames)&mask;
    if (s.valid<2048) s.valid+=opxy::block_frames;
    if (alias && s.alias_valid<2048) s.alias_valid+=frames;
    if (verb && s.reverb_valid<2048) s.reverb_valid+=opxy::block_frames;
    // Even at zero Mix the delay histories above must advance.
    if (!wet) return;
    // The Q15 layers change the high word of the mono input. Put its
    // low word back so quiet sends retain the full original waveform.
    if (wet<16384) {
        for (u32 n=0;n<frames;++n) {
            const i32 detail=centerSample(left[n],right[n]) & 65535;
            left[n]=blend(left[n],wet_l[n]*65536+detail,wet);
            right[n]=blend(right[n],wet_r[n]*65536+detail,wet);
        }
        return;
    }
    if (wet==16384) {
        for (u32 n=0;n<frames;++n) {
            const i32 detail=centerSample(left[n],right[n]) & 65535;
            left[n]=wet_l[n]*65536+detail;
            right[n]=wet_r[n]*65536+detail;
        }
        return;
    }
    // Above the midpoint fade the entire original, including its low
    // word, and lift only the difference. Accumulate in Q29 for headroom.
    const i32 fade=wet==32767 ? 16384 : wet-16384;
    const i32 boost=16384+fade/5;
    const i32 keep=16384-fade;
    for (u32 n=0;n<frames;++n) {
        const i32 mid=centerSample(left[n],right[n]);
        const i32 offset=(((mid & 65535)*keep)>>16)-(mid>>16)*(boost-keep);
        left[n]=opxy::q31::shift_left(wet_l[n]*boost+offset,2);
        right[n]=opxy::q31::shift_left(wet_r[n]*boost+offset,2);
    }
}

/// Publish a short activity hold for the display. Probe eight stereo frames
/// per block, rotating the offset to avoid tracking the same waveform phase.
/// This tap precedes the wet path and never modifies samples or controls.
void process(State& s, opxy::Buffer b, opxy::Channel left, opxy::Channel right,
             opxy::Parameters p, const opxy::AudioContext& audio) {
    opxy::u32 signal=0;
    for (opxy::u32 i=(s.write>>6)&7u;i<opxy::block_frames;i+=8) {
        const opxy::i32 a=left[i], c=right[i];
        signal|=static_cast<opxy::u32>((a^(a>>31))|(c^(c>>31)));
    }
    // Hold 80 blocks (116 ms) across note zero crossings. Allow quiet send levels.
    if (signal>=2048u) s.activity=80;
    else if (s.activity) --s.activity;
    process(s,b,left,right,p);
    audio.publish_word(0,s.activity);
}
}
