#include "../fx.cpp"
#include <cstdio>
#include <cmath>
using namespace rainworld;
static opxy::i32 scratch[buffer_words], l[64],r[64], p[8];
static State s;
static void block() { process(s,{scratch,buffer_words},l,r,p); }
static bool check(bool ok, const char* message) { if(!ok) std::printf("FAIL %s\n",message); return ok; }
/// A stereo source and its precomputed center must generate identical
/// wet textures, including after both the alias and reverb rings wrap.
static bool monoReturn() {
    static opxy::i32 history[buffer_words];
    opxy::i32 a[64], b[64];
    State reference{};
    initialize(s);
    opxy::u32 seed=19;
    for (auto& value : p) value=0x50000000;
    p[2]=0x10000000;
    p[3]=0x40000000;
    p[7]=0x7fffffff;
    bool wide=false;
    for (unsigned k=0;k<160;++k) {
        if (k==60) p[3]=0x7fffffff;
        for (unsigned n=0;n<64;++n) {
            seed=1664525u*seed+1013904223u;
            const auto v=(static_cast<opxy::i32>(seed>>4)-134217728)*2;
            const auto side=k<96 ? 175000000 : 0;
            l[n]=v+side;
            r[n]=v-side;
            a[n]=b[n]=v;
        }
        process(reference,{history,buffer_words},a,b,p);
        block();
        for (unsigned n=0;n<64;++n) {
            if (l[n]!=a[n] || r[n]!=b[n]) return false;
            wide |= l[n]!=r[n];
        }
    }
    return wide;
}

/// Check the dry stereo blend, exact cancellation of opposite polarities,
/// and effect isolation with a hard-panned signal and all layers bypassed.
static bool routing() {
    for (auto& value : p) value=0;
    const opxy::i32 input=0x30000000;
    const opxy::i32 levels[]={0x20000000,0x40000000,0x7fffffff};
    for (auto mix : levels) {
        p[3]=mix;
        initialize(s);
        for (unsigned n=0;n<64;++n) { l[n]=input; r[n]=-input; }
        block();
        for (unsigned n=0;n<64;++n) {
            if (mix==0x20000000) {
                if (std::abs(l[n]-input/2)>65536 || std::abs(r[n]+input/2)>65536) return false;
            } else if (l[n] || r[n]) return false;
        }
        initialize(s);
        for (unsigned n=0;n<64;++n) { l[n]=(n&1) ? input : 0; r[n]=input-l[n]; }
        block();
        for (unsigned n=0;n<64;++n) {
            if (mix==0x40000000 && (l[n]!=r[n] || std::abs(l[n]-input/2)>65536)) return false;
            if (mix==0x7fffffff && (std::abs(l[n])>65536 || std::abs(r[n])>65536)) return false;
        }
    }
    return true;
}

/// Check full-range dry and processed samples against a wide interpolation.
static bool mixPrecision() {
    const opxy::i32 values[]={-2147483647-1,-123456789,-1,0,1,123456789,2147483647};
    const opxy::i32 gains[]={0,1,4915,8192,9929,16383,16384};
    for (auto x : values) for (auto y : values) {
        if (centerSample(x,y)!=((opxy::i64{x}+y)>>1)) return false;
        for (auto g : gains) {
            const auto ref=x+(((opxy::i64{y}-x)*g)>>14);
            const auto result=blend(x,y,g);
            if (result<ref || result>ref+1 || (x==y && result!=x)) return false;
        }
    }
    return true;
}

// Exercise dry history, both Mix ranges, ramps, ring
// wraparound, resets with dirty memory and a long silent tail.
static bool transitions() {
    // Reference uses a 64-bit center and adds the Q15 processing difference
    // to it before the crossfade. Includes the room and gain protection.
    const opxy::i32 baseline[16][2]={
        {6465, -4373}, {6994, 10546}, {2323, 12874}, {-3244, 3436},
        {1872, -2573}, {-1196, 2978}, {2392, 9688}, {6230, 687},
        {15037, -5479}, {-3603, -8259}, {-158, -1039}, {19, 365},
        {-36, 0}, {7, -28}, {12, -30}, {-12, 9},
    };
    opxy::u32 seed=17, sum=2166136261u;
    for (unsigned b=0;b<1024;++b) {
        if (b==0 || b==407) initialize(s);
        if (b%128==0) {
            for (unsigned i=0;i<8;++i) {
                seed=1664525u*seed+1013904223u;
                p[i]=static_cast<opxy::i32>(seed>>1);
            }
            if (b==0 || b==256) p[0]=p[4]=0;
            p[4]>>=1;
            p[5]=0;
            p[3]=b==0 ? 0 : b==128 ? 0x40000000 : b==256 ? 0x7fffffff : p[3];
        }
        for (unsigned n=0;n<64;++n) {
            seed=1664525u*seed+1013904223u;
            l[n]=b<640 ? static_cast<opxy::i32>(seed>>1)-1073741824 : 0;
            seed=1664525u*seed+1013904223u;
            r[n]=b<640 ? static_cast<opxy::i32>(seed>>1)-1073741824 : 0;
        }
        for (unsigned n=0;n<64;++n) l[n]=r[n]=l[n]/2+r[n]/2;
        block();
        if (b%64==63) {
            const auto* expected=baseline[b/64];
            if (l[13]/65536!=expected[0] || r[39]/65536!=expected[1]) return false;
        }
        for (unsigned n=0;n<64;++n) {
            sum=(sum^static_cast<opxy::u32>(l[n]))*16777619u;
            sum=(sum^static_cast<opxy::u32>(r[n]))*16777619u;
        }
    }
    // Also protect every sample of the optimized signal against drift.
    return sum==3634331889u;
}

/// Check both channels against the per-frame reference through delay wrap, Spread reversals,
/// and restarting Alias and Reverb at different positions in the audio buffer.
static bool delayContinuity() {
    for (auto& sample : scratch) sample=12345;
    for (unsigned i=0;i<8;++i) p[i]=params::kTable[i].defaultWord;
    p[2]=0;
    p[3]=0x40000000;
    initialize(s);
    opxy::u32 seed=7, sum=2166136261u;
    for (unsigned b=0;b<4096;++b) {
        // 257 blocks moves the restart by one block each time. The off
        // interval is long enough for both smoothed controls to reach zero.
        p[0]=p[7]=(b%257<128) ? 0x60000000 : 0;
        for (unsigned n=0;n<64;++n) {
            seed=1664525u*seed+1013904223u;
            l[n]=static_cast<opxy::i32>(seed>>2)-536870912;
            r[n]=l[n]/2;
        }
        block();
        for (unsigned n=0;n<64;++n) {
            sum=(sum^static_cast<opxy::u32>(l[n]))*16777619u;
            sum=(sum^static_cast<opxy::u32>(r[n]))*16777619u;
        }
    }
    return sum==2212361619u;
}

/// Protect both bright reflections and the first four diffuse delay taps.
/// Reverb is at 80 and Mix is at its midpoint. Check the first 44 blocks
/// (2816 frames) of the impulse response, including all four delay taps.
static bool firstReflections() {
    initialize(s);
    for (auto& value : p) value=0;
    p[3]=0x40000000;
    p[7]=1717986918;
    opxy::u32 sum=2166136261u;
    for (unsigned b=0;b<44;++b) {
        for (unsigned n=0;n<64;++n) l[n]=r[n]=(b==0 && n==0) ? 0x40000000 : 0;
        block();
        for (unsigned n=0;n<64;++n) {
            sum=(sum^static_cast<opxy::u32>(l[n]))*16777619u;
            sum=(sum^static_cast<opxy::u32>(r[n]))*16777619u;
        }
    }
    return sum==1913329093u;
}

/// A bipolar hit cancels in the eight-frame average, isolating the two
/// full-rate reflection taps. Its derivative spans a block boundary,
/// and the right tap must read its last sample before the ring overwrites it.
static bool brightReflections() {
    initialize(s);
    for (auto& sample : scratch) sample=12345;
    for (auto& value : p) value=0;
    p[3]=0x40000000;
    p[7]=1717986918;
    const opxy::i32 reflection[]={4096*65536,-8191*65536,4096*65536};
    for (unsigned b=0;b<68;++b) {
        for (unsigned n=0;n<64;++n) l[n]=r[n]=0;
        if (!b) {
            l[62]=r[62]=0x40000000;
            l[63]=r[63]=-0x40000000;
        }
        block();
        if (!b) continue;
        for (unsigned n=0;n<64;++n) {
            const unsigned frame=b*64+n;
            const unsigned a=frame-(1920+62), c=frame-(2048+62);
            if (l[n]!=(a<3 ? reflection[a] : 0)) return false;
            if (r[n]!=(c<3 ? -reflection[c] : 0)) return false;
        }
    }
    return true;
}

/// The first frame precedes every Spread tap. Inspect each reverb send
/// before any feedback arrives, using a fresh impulse at each setting.
static bool reverbDistance() {
    for (auto& value : p) value=0;
    p[3]=0x40000000;
    p[7]=1717986918;
    const opxy::i32 positions[]={0,0x60000000,0x70000000,0x7fffffff};
    const int early[]={4096,4096,3584,3072};
    const int diffuse[]={263,263,279,295};
    for (unsigned i=0;i<4;++i) {
        initialize(s);
        p[6]=positions[i];
        for (unsigned n=0;n<64;++n) l[n]=r[n]=n ? 0 : 0x40000000;
        block();
        if (scratch[7*sz]!=early[i] || scratch[0]!=diffuse[i]) return false;
        if (l[0]!=16384*65536 || r[0]!=l[0]) return false;
    }
    return true;
}

/// Both halves of a pair must excite the Noise envelope. Input polarity
/// and frame order must not affect its level or open the gate on silence.
static bool noisePairs() {
    for (auto& value : p) value=0;
    p[3]=0x40000000;
    p[4]=0x40000000;
    for (unsigned active=0;active<2;++active) {
        initialize(s);
        for (unsigned n=0;n<64;++n) l[n]=r[n]=0;
        l[62+active]=r[62+active]=active ? -0x40000000 : 0x40000000;
        block();
        // One magnitude of 16384, averaged with zero and attacked by 1/8.
        if (s.noise_env!=1024) return false;
        for (unsigned n=0;n<64;++n) {
            if (n!=62+active && (l[n] || r[n])) return false;
            l[n]=r[n]=0;
        }
        block();
        if (s.noise_env<=0 || s.noise_env>=1024) return false;
        for (unsigned n=0;n<64;++n) if (l[n] || r[n]) return false;
    }
    return true;
}

/// At Noise 100..200 the grain waveform should only change gain. Subtract
/// the same centered source at Mix 100, allowing one Q15 count of rounding.
static bool noiseTrim() {
    for (auto& value : p) value=0;
    p[3]=0x40000000;
    static int full[48][64];
    for (unsigned step=0;step<=4;++step) {
        p[4]=step==4 ? 0x7fffffff : 0x40000000+step*0x10000000;
        initialize(s);
        for (unsigned b=0;b<48;++b) {
            for (unsigned n=0;n<64;++n) l[n]=r[n]=((n&2) ? 1 : -1)*static_cast<int>(b+1)*8388608;
            block();
            for (unsigned n=0;n<64;++n) {
                const int source=((n&2) ? 1 : -1)*static_cast<int>(b+1)*128;
                const int residue=l[n]/65536-source;
                if (!step) full[b][n]=residue;
                if (l[n]!=r[n] || std::abs(4*residue-full[b][n]*(4-static_cast<int>(step)))>4)
                    return false;
                if (step==4 && residue) return false;
            }
        }
    }
    // Both endpoints are silent, even on a direct jump between them.
    for (int pass=0;pass<2;++pass) {
        p[4]=pass ? 0x7fffffff : 0;
        for (int b=0;b<120;++b) {
            for (unsigned n=0;n<64;++n) l[n]=r[n]=0x10000000;
            block();
            for (auto v:l) if (v!=4096*65536) return false;
        }
    }
    return true;
}

/// Measure steady-state Saturation on both polarities with the other effects off.
/// Check soft compression, continuity, full-scale headroom and exact bypass.
static bool tapeResponse() {
    for (auto& value : p) value=0;
    p[3]=0x40000000;
    const opxy::i32 settings[]={0,0x20000000,0x40000000,0x60000000,0x7fffffff};
    int lastPeak=32768;
    for (auto amount : settings) {
        p[5]=amount;
        initialize(s);
        int last=0;
        for (int x=0;x<=32768;x+=128) {
            const int pos=x==32768 ? 32767 : x;
            for (unsigned n=0;n<64;++n) l[n]=r[n]=(n<32 ? pos : -x)*65536;
            block();
            const int out=l[28]/65536;
            if (l[28]!=r[28] || out<last || std::abs(out+l[60]/65536)>1) return false;
            if (!amount && out!=pos) return false;
            if (amount==0x7fffffff && x==256 && out<2*x) return false;
            last=out;
        }
        if (last>=lastPeak) return false;
        lastPeak=last;
    }
    // Sweep from maximum to zero across block boundaries. No polarity
    // wrap on the loudest signal, and no stored sample after bypass.
    p[5]=0;
    for (int k=0;k<110;++k) {
        for (unsigned n=0;n<64;++n) l[n]=r[n]=0x7fffffff;
        block();
        for (auto v:l) if (v<=0) return false;
    }
    return !s.tape && !s.tape_out && l[0]==0x7fffffff;
}

/// A saturated hit carries into the next pair across a block boundary.
/// Reset removes all memory. Mix zero must retain the original stereo input.
static bool tapeHistory() {
    for (auto& value : p) value=0;
    p[3]=0x40000000; p[5]=0x7fffffff;
    for (int pass=0;pass<2;++pass) {
        initialize(s);
        for (unsigned n=0;n<64;++n) l[n]=r[n]=n>=62 ? 0x30000000 : 0;
        block();
        if (pass) initialize(s);
        for (unsigned n=0;n<64;++n) l[n]=r[n]=0;
        block();
        if (!pass && !(l[0]>l[1] && l[1]>0)) return false;
        for (unsigned n=pass ? 0 : 2;n<64;++n) if (l[n] || r[n]) return false;
    }
    initialize(s); p[3]=0;
    for (unsigned n=0;n<64;++n) { l[n]=123456789; r[n]=987654321; }
    block();
    for (unsigned n=0;n<64;++n) if (l[n]!=123456789 || r[n]!=987654321) return false;
    return true;
}

int main() {
    if (!check(noiseTrim(),"Noise trim changed the grain or the original level")) return 1;
    if (!check(tapeResponse(),"Saturation compression, symmetry or bypass changed")) return 1;
    if (!check(tapeHistory(),"Saturation lost continuity, reset or dry routing")) return 1;
    if (!check(brightReflections(),"full-rate reflections lost timing, polarity or isolation")) return 1;
    if (!check(firstReflections(),"first reverb reflections changed")) return 1;
    if (!check(reverbDistance(),"high Spread changed the reverb balance or direct attack")) return 1;
    if (!check(noisePairs(),"Noise missed a short hit or leaked onto a silent frame")) return 1;
    if (!check(delayContinuity(),"delay output changed at wrap or restart")) return 1;
    for (int env=0;env<=32768;++env)
        if (!check(noiseLimit(env)==env/5,"noise limiter rounding changed")) return 1;
    if (!check(mixPrecision(),"Mix rounding exceeds one Q31 count")) return 1;
    if (!check(monoReturn(),"stereo source must feed the same wet path as its center")) return 1;
    if (!check(routing(),"mono wet or stereo dry routing changed")) return 1;
    if (!check(transitions(),"stereo output changed across control transitions")) return 1;
    // Mix and Noise span 0 to 200 on the preview scales.
    const int initial[8]={50,40,50,70,0,0,40,40};
    for (unsigned i=0;i<8;++i) {
        const double travel=params::kTable[i].defaultWord/2147483647.0;
        const double displayed=travel*(i==3 || i==4 ? 200 : 100);
        if (!check(std::abs(displayed-initial[i])<0.01,"factory settings changed")) return 1;
    }
    // Check the eight saved slots, including the double-range Noise word.
    for (unsigned i=0;i<8;++i) p[i]=static_cast<opxy::i32>((i+1)*65536+65535);
    initialize(s);
    block();
    if(!check(s.alias==1 && s.clock==2 && s.tone==3 && s.mix==4 &&
              s.noise==11 && s.tape==6 && s.spread==7 && s.reverb==8,
              "saved control order or Q31 truncation changed")) return 1;
    p[0]=0x7fffffff; p[1]=-1; p[7]=0;
    block();
    if(!check(s.alias==4096 && s.clock==1 && s.reverb==7,
              "control smoothing changed during automation")) return 1;
    for (unsigned i=0;i<8;++i) p[i]=0;
    for (unsigned i=0;i<buffer_words;++i) scratch[i]=123456;
    p[1]=0x33333333; p[2]=0x40000000; p[4]=p[5]=0;
    initialize(s);
    for (unsigned n=0;n<64;++n) { l[n]=123456789; r[n]=-123456789; }
    block();
    for(unsigned n=0;n<64;++n) if(!check(l[n]==123456789 && r[n]==-123456789,"zero mix must preserve input exactly")) return 1;
    initialize(s); p[3]=0x40000000;
    for(unsigned b=0;b<40;++b) { for(unsigned n=0;n<64;++n) l[n]=r[n]=0; block(); for(unsigned n=0;n<64;++n) if(!check(l[n]==0 && r[n]==0,"scratch garbage or silence produced audio")) return 1; }
    initialize(s); p[7]=0x7fffffff;
    bool tail=false;
    for(unsigned b=0;b<180;++b) { for(unsigned n=0;n<64;++n) l[n]=r[n]=(b==0&&n==0)?0x40000000:0; block(); if(b>24) for(unsigned n=0;n<64;++n) tail |= l[n] || r[n]; }
    if(!check(tail,"reverb has no tail")) return 1;
    // A reverb tail should spread a mono impulse across stereo, persist,
    // and decay rather than sustaining indefinitely at the highest setting.
    initialize(s); p[7]=0x7fffffff;
    bool stereo_tail=false; double early_energy=0, late_energy=0;
    for (unsigned b=0;b<3000;++b) {
        for (unsigned n=0;n<64;++n) l[n]=r[n]=(b==0&&n==0)?0x60000000:0;
        block();
        for (unsigned n=0;n<64;++n) {
            if (b>30 && b<600 && l[n]!=r[n]) stereo_tail=true;
            if (b>=50 && b<400) early_energy+=std::abs(static_cast<double>(l[n]))+std::abs(static_cast<double>(r[n]));
            if (b>=2600) late_energy+=std::abs(static_cast<double>(l[n]))+std::abs(static_cast<double>(r[n]));
        }
    }
    if(!check(stereo_tail && early_energy>0 && late_energy<early_energy,"reverb must produce a decaying stereo tail")) return 1;
    initialize(s); p[0]=0; p[7]=0; p[3]=0x40000000; p[4]=p[5]=0;
    for(unsigned n=0;n<64;++n) l[n]=r[n]=0x10000000;
    block();
    if(!check(l[40]>0x0fff0000 && l[40]<0x10010000,"clean wet path gain")) return 1;
    // Full extended mix removes the original signal, retaining only the
    // processing difference. With all effects off it is exactly zero.
    initialize(s); p[3]=0x7fffffff;
    for (unsigned n=0;n<64;++n) l[n]=r[n]=123456789;
    block();
    if(!check(l[40]==0 && r[40]==0,"200 mix must remove clean input")) return 1;
    // Midpoint keeps the previous 100% behavior.
    initialize(s); p[3]=0x40000000;
    for (unsigned n=0;n<64;++n) l[n]=r[n]=123456789;
    block();
    if(!check(l[40]==123456789 && r[40]==l[40],"100 mix must preserve clean input")) return 1;
    // Noise adds a texture while preserving the original signal at zero.
    opxy::i32 clean[64];
    p[4]=0; initialize(s);
    for (unsigned b=0;b<20;++b) { for(unsigned n=0;n<64;++n) l[n]=r[n]=static_cast<opxy::i32>(400000000.0*std::sin((b*64+n)*0.43)); block(); }
    for(unsigned n=0;n<64;++n) clean[n]=l[n];
    p[4]=0x40000000; initialize(s);
    for (unsigned b=0;b<20;++b) { for(unsigned n=0;n<64;++n) l[n]=r[n]=static_cast<opxy::i32>(400000000.0*std::sin((b*64+n)*0.43)); block(); }
    bool noisy=false; for(unsigned n=0;n<64;++n) noisy |= l[n]!=clean[n];
    if(!check(noisy,"noise must add signal-dependent texture")) return 1;
    opxy::i32 high_noise[64]; for(unsigned n=0;n<64;++n) high_noise[n]=l[n];
    p[4]=0x20000000; initialize(s);
    for (unsigned b=0;b<20;++b) { for(unsigned n=0;n<64;++n) l[n]=r[n]=static_cast<opxy::i32>(400000000.0*std::sin((b*64+n)*0.43)); block(); }
    bool different=false; for(unsigned n=0;n<64;++n) different |= l[n]!=high_noise[n];
    if(!check(different,"noise values must change texture")) return 1;
    for(unsigned b=0;b<20;++b) { for(unsigned n=0;n<64;++n) l[n]=r[n]=0; block(); for(unsigned n=0;n<64;++n) if(!check(l[n]==0 && r[n]==0,"noise must stop with input")) return 1; }
    // A moderate setting must produce an audible-scale residual on a quiet
    // tone, rather than merely changing one or two integer samples.
    p[4]=386547057; initialize(s);
    double signal_energy=0, residual_energy=0;
    for (unsigned b=0;b<100;++b) {
        for (unsigned n=0;n<64;++n) l[n]=r[n]=static_cast<opxy::i32>(171798691.0*std::sin((b*64+n)*0.062689));
        block();
        if (b<10) continue;
        for (unsigned n=0;n<64;++n) {
            double input=171798691.0*std::sin((b*64+n)*0.062689);
            double difference=static_cast<double>(l[n])-input;
            signal_energy+=input*input; residual_energy+=difference*difference;
        }
    }
    if(!check(residual_energy>signal_energy*0.01 && residual_energy<signal_energy*0.5,"moderate noise must be audible and bounded")) return 1;
    // At Noise 100, the added layer remains below the input on a steady
    // test tone while still producing a distinct texture.
    p[4]=0x40000000; initialize(s); signal_energy=0; residual_energy=0;
    for (unsigned b=0;b<100;++b) {
        for (unsigned n=0;n<64;++n) l[n]=r[n]=static_cast<opxy::i32>(171798691.0*std::sin((b*64+n)*0.062689));
        block();
        if (b<10) continue;
        for (unsigned n=0;n<64;++n) {
            double input=171798691.0*std::sin((b*64+n)*0.062689);
            double difference=static_cast<double>(l[n])-input;
            signal_energy+=input*input; residual_energy+=difference*difference;
        }
    }
    if(!check(residual_energy>signal_energy*0.01 && residual_energy<signal_energy*0.10,"full noise must be audible and remain below input")) return 1;
    // Spread should decorrelate a mono signal. Reinitialization must not
    // expose stale reverb data from the shared effect buffer.
    p[4]=0; p[6]=0x7fffffff; p[7]=0; initialize(s);
    bool stereo=false;
    for (unsigned b=0;b<50;++b) { for(unsigned n=0;n<64;++n) l[n]=r[n]=static_cast<opxy::i32>(400000000.0*std::sin((b*64+n)*0.13)); block(); for(unsigned n=0;n<64;++n) stereo |= l[n]!=r[n]; }
    if(!check(stereo,"spread must produce stereo movement")) return 1;
    p[6]=0; p[7]=0x7fffffff; initialize(s);
    for(unsigned b=0;b<40;++b) { for(unsigned n=0;n<64;++n) l[n]=r[n]=0; block(); for(unsigned n=0;n<64;++n) if(!check(l[n]==0 && r[n]==0,"reset must hide old reverb memory")) return 1; }
    p[7]=0;
    // Compare Alias on its own with the clean wet path.
    opxy::i32 baseline[64];
    p[4]=p[5]=0; p[0]=p[6]=p[7]=0; p[3]=0x40000000;
    initialize(s);
    for (unsigned b=0;b<10;++b) { for(unsigned n=0;n<64;++n) l[n]=r[n]=static_cast<opxy::i32>(400000000.0*std::sin((b*64+n)*0.43)); block(); }
    for(unsigned n=0;n<64;++n) baseline[n]=l[n];
    initialize(s); p[0]=0x7fffffff;
    for (unsigned b=0;b<10;++b) { for(unsigned n=0;n<64;++n) l[n]=r[n]=static_cast<opxy::i32>(400000000.0*std::sin((b*64+n)*0.43)); block(); }
    bool alias_changes=false; for(unsigned n=0;n<64;++n) alias_changes |= l[n]!=baseline[n];
    if(!check(alias_changes,"alias control must alter waveform independently")) return 1;
    // Alias gain should scale linearly from half to full for a quiet input,
    // away from saturation. Compare the added layer against the same dry run.
    opxy::i32 half_alias[64], no_alias[64];
    p[1]=0x40000000; p[2]=0x7fffffff; p[3]=0x40000000;
    p[4]=p[5]=p[6]=p[7]=0;
    for (unsigned mode=0;mode<3;++mode) {
        p[0]=mode==0?0:mode==1?0x40000000:0x7fffffff;
        initialize(s);
        for (unsigned b=0;b<20;++b) {
            for (unsigned n=0;n<64;++n) l[n]=r[n]=static_cast<opxy::i32>(80000000.0*std::sin((b*64+n)*0.43));
            block();
        }
        if(mode==0) for(unsigned n=0;n<64;++n) no_alias[n]=l[n];
        if(mode==1) for(unsigned n=0;n<64;++n) half_alias[n]=l[n];
    }
    double half_energy=0, full_energy=0;
    for(unsigned n=0;n<64;++n) {
        const double a=static_cast<double>(half_alias[n])-no_alias[n];
        const double b=static_cast<double>(l[n])-no_alias[n];
        half_energy+=a*a; full_energy+=b*b;
    }
    if(!check(half_energy>0 && full_energy>half_energy*3.5 && full_energy<half_energy*4.5,"alias level must scale linearly")) return 1;
    // Clock's normalized endpoints map to 2 kHz and 14 kHz.
    p[0]=0x7fffffff; p[1]=p[5]=0; initialize(s);
    for (unsigned n=0;n<64;++n) l[n]=r[n]=0;
    block();
    const opxy::u32 low_inc=2000u*65536u/44100u;
    if(!check(s.phase_alias==((64u*low_inc)&65535u),"minimum alias clock")) return 1;
    p[1]=0x7fffffff; initialize(s); block();
    const opxy::u32 high_inc=14000u*65536u/44100u;
    if(!check(s.phase_alias==((64u*high_inc)&65535u),"maximum alias clock")) return 1;
    // A 1 kHz input and a 9.2 kHz sample clock create an image near
    // 8.2 kHz. Low Tone should add energy near half that image frequency.
    static double samples[2][8192];
    p[0]=0x7fffffff; p[5]=0; p[3]=0x40000000; p[1]=1288490188; p[4]=p[6]=p[7]=0;
    for (unsigned mode=0;mode<2;++mode) {
        p[2]=mode ? 0x7fffffff : 0; initialize(s);
        for (unsigned block_index=0;block_index<160;++block_index) {
            for(unsigned n=0;n<64;++n) l[n]=r[n]=static_cast<opxy::i32>(214748364.0*std::sin((block_index*64+n)*6.283185307179586*1000.0/44100.0));
            block();
            if(block_index>=32) for(unsigned n=0;n<64;++n) samples[mode][(block_index-32)*64+n]=l[n];
        }
    }
    double peak[2]={0,0};
    for(unsigned mode=0;mode<2;++mode) for(int hz=4050;hz<=4150;hz+=5) {
        double re=0, im=0;
        for(unsigned n=0;n<8192;++n) { double phase=n*6.283185307179586*hz/44100.0; re+=samples[mode][n]*std::cos(phase); im+=samples[mode][n]*std::sin(phase); }
        double power=re*re+im*im; if(power>peak[mode]) peak[mode]=power;
    }
    if(!check(peak[0]>peak[1]*4,"low tone should add an octave-down alias image")) return 1;
    // A held level must still produce moving grit, centered for mono input.
    initialize(s); p[0]=0; p[3]=0x7fffffff; p[4]=386547057;
    for(unsigned b=0;b<80;++b) {
        for(unsigned n=0;n<64;++n) l[n]=r[n]=0x10000000;
        block();
    }
    bool varying=false;
    for(unsigned n=0;n<64;++n) {
        varying |= l[n]!=l[0];
        if(!check(l[n]==r[n],"dither must keep a centered source centered")) return 1;
    }
    if(!check(varying,"noise must not lock to a constant sample")) return 1;

    // The spatial sends should reject a sustained DC level after settling.
    initialize(s); p[4]=0; p[6]=0x7fffffff;
    for(unsigned b=0;b<80;++b) {
        for(unsigned n=0;n<64;++n) l[n]=r[n]=0x10000000;
        block();
    }
    for(unsigned n=0;n<64;++n)
        if(!check(std::abs(l[n])<150000 && std::abs(r[n])<150000,"bass in spread return")) return 1;

    // At a low clock, measure leakage of a bass fundamental into Alias.
    initialize(s); p[6]=0; p[0]=p[2]=0x7fffffff; p[1]=0;
    double in_phase=0, quadrature=0;
    for(unsigned b=0;b<160;++b) {
        for(unsigned n=0;n<64;++n)
            l[n]=r[n]=static_cast<opxy::i32>(200000000.0*std::sin((64*b+n)*6.283185307179586/400));
        block();
        if(b<35) continue;
        for(unsigned n=0;n<64;++n) {
            double phase=(64*b+n)*6.283185307179586/400;
            in_phase+=l[n]*std::sin(phase);
            quadrature+=l[n]*std::cos(phase);
        }
    }
    const double leakage=std::sqrt(in_phase*in_phase+quadrature*quadrature)/(4000*200000000.0);
    if(!check(leakage<0.15,"alias layer must suppress the bass fundamental")) return 1;

    // The interior alias clock retains its original 0.25% depth.
    initialize(s); p[1]=0x40000000;
    const unsigned center=8000u*65536u/44100u;
    bool drifted=false;
    for(unsigned b=0;b<1024;++b) {
        const unsigned before=s.phase_alias;
        for(unsigned n=0;n<64;++n) l[n]=r[n]=0;
        block();
        int shift=static_cast<int>((s.phase_alias-before-64u*center+32768u)&65535u)-32768;
        drifted |= shift!=0;
        if(!check(std::abs(shift)<=64*static_cast<int>(center/400),"default clock drift exceeds bounds")) return 1;
    }
    if(!check(drifted,"interior alias clock must drift")) return 1;
    return 0;
}
