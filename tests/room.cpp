#include "../fx.cpp"
#include <cstdio>
#include <cmath>
using namespace rainworld;
static opxy::i32 scratch[buffer_words], l[64],r[64], p[8];
static State s;
static void block() { process(s,{scratch,buffer_words},l,r,p); }
static bool check(bool ok, const char* message) { if(!ok) std::printf("FAIL %s\n",message); return ok; }
/// Compare both heads with a direct read per sample. Exercise all 32 write
/// positions and 33 history lengths, especially the single-sample wrap.
static bool octaveWindows() {
    opxy::i32 line[2048], result[64];
    for (unsigned i=0;i<2048;++i) line[i]=int((i*17749u)&65535u)-32768;
    initialize(s);
    for (unsigned write=0;write<2048;write+=64) {
        s.write=write;
        for (unsigned valid=0;valid<=2048;valid+=64) {
            s.alias_valid=valid;
            octaveLayer(s,line,result);
            for (unsigned n=0;n<64;++n) {
                const auto read=[&](unsigned cursor) {
                    const unsigned age=64+cursor/2-(n+1)/2;
                    return valid<age ? 0 : line[(write-age)&2047u];
                };
                const int a=read(write),b=read(write^1024u);
                const int weight=write<1024 ? int(write+n) : int(2047-write-n);
                if (result[n]!=b+(((a-b)*weight+512)>>10)) return false;
            }
        }
    }
    return true;
}

/// The 2 kHz overload case used to hit both rails at a -6 dBFS input.
/// Isolate the wet path at Mix 100 and check release after the tone stops.
static bool hotAlias() {
    for (unsigned i=0;i<8;++i) p[i]=params::kTable[i].defaultWord;
    p[3]=0x40000000;
    initialize(s);
    int peak=0;
    const double amplitude=2147483647.0*std::pow(10.0,-6.0/20.0);
    for (unsigned b=0;b<1500;++b) {
        for (unsigned n=0;n<64;++n)
            l[n]=r[n]=int(amplitude*std::sin((64*b+n)*6.283185307179586*2000/44100));
        block();
        for (unsigned n=0;n<64;++n) {
            if (std::abs(l[n]/65534)>peak) peak=std::abs(l[n]/65534);
            if (std::abs(r[n]/65534)>peak) peak=std::abs(r[n]/65534);
        }
    }
    if (peak<20000 || peak>=32767 || s.alias_trim<=0 || s.alias_trim>28672) return false;
    for (unsigned b=0;b<2048;++b) {
        for (unsigned n=0;n<64;++n) l[n]=r[n]=0;
        block();
    }
    if (s.alias_trim) return false;
    for (unsigned b=0;b<128;++b) {
        for (unsigned n=0;n<64;++n) l[n]=r[n]=(n&1) ? 0x4000000 : -0x4000000;
        block();
        if (s.alias_trim) return false;
    }
    return true;
}


/// Compare the integrated decay of an isolated impulse against the original
/// room's 40 dB decay times, allowing 10% for the new tap spacing.
static bool roomDecay() {
    const int amounts[]={40,80,100};
    const int referenceMs[]={319,512,714};
    constexpr unsigned blocks=2048;
    static double energy[blocks];
    for (unsigned k=0;k<3;++k) {
        initialize(s);
        for (auto& value : p) value=0;
        p[3]=0x7fffffff;
        p[7]=int((2147483647LL*amounts[k]+50)/100);
        double total=0;
        for (unsigned b=0;b<blocks;++b) {
            for (unsigned n=0;n<64;++n) l[n]=r[n]=(!b && !n) ? 0x40000000 : 0;
            block();
            energy[b]=0;
            for (unsigned n=0;n<64;++n)
                energy[b]+=double(l[n])*l[n]+double(r[n])*r[n];
            total+=energy[b];
        }
        if (total==0 || energy[blocks-1]!=0) return false;
        double tail=0;
        unsigned b=blocks;
        while (b && tail<total*0.0001) tail+=energy[--b];
        const int timeMs=int(b*64000u/44100u);
        if (std::abs(timeMs-referenceMs[k])>referenceMs[k]/10) return false;
    }
    return true;
}

int main() {
    if (!check(octaveWindows(),"octave delay wrap, validity or crossfade changed")) return 1;
    if (!check(hotAlias(),"hot alias overload, release or quiet signal gain changed")) return 1;
    if (!check(roomDecay(),"reverb tail too short, too long or stuck at silence")) return 1;
    return 0;
}
