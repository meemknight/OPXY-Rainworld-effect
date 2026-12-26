#include "../fx.cpp"
#include <cstdio>

namespace {
using namespace rainworld;
using opxy::i32;
using opxy::i64;

i32 scratch[buffer_words], left[64], right[64], controls[8];
State state;

/// Exercise both sides of the old 16-bit boundaries and full-scale rails.
constexpr i32 samples[] = {-2147483647-1, -65537, -65536, -65535, -257, -1,
                           0, 1, 255, 256, 65535, 65536, 65537, 2147483647};

/// Compare the clean signal with a wide reference, including OP-XY 30/99,
/// preview 30/200, center, and complete removal at maximum Mix.
bool checkClean(bool mono) {
    constexpr i32 settings[] = {0, 65536, 322122547, 650752620, 0x3fffffff,
                                0x40000000, 0x40010000, 0x60000000, 0x7fffffff};
    constexpr unsigned count=sizeof(samples)/sizeof(samples[0]);
    for (auto mix : settings) {
        initialize(state);
        controls[3]=mix;
        for (auto x : samples) {
            for (unsigned n=0;n<64;++n) {
                left[n]=x;
                right[n]=mono ? x : samples[n%count];
            }
            process(state,{scratch,buffer_words},left,right,controls);
            for (unsigned n=0;n<64;++n) {
                const auto y=mono ? x : samples[n%count];
                const i64 center=(i64{x}+y)>>1;
                const i32 amount=mix>>16;
                auto correct=[&](i64 dry,i64 actual) {
                    if (amount<=16384) {
                        const i64 ideal=dry+(((center-dry)*amount)>>14);
                        return actual>=ideal && actual<=ideal+(mono ? 0 : 1);
                    }
                    if (amount==32767) return actual==0;
                    const i64 ideal=(center*(32768-amount))>>14;
                    return actual<=ideal && actual>=ideal-3;
                };
                if (!correct(x,left[n]) || !correct(y,right[n])) return false;
            }
        }
    }
    return true;
}

/// A 64-frame triangle below one Q15 step must survive after all layers
/// have ramped down. Exercise an ongoing send without resetting the DSP.
bool checkReturnToClean() {
    initialize(state);
    for (auto& value : controls) value=0x40000000;
    controls[3]=650752620;
    for (int b=0;b<256;++b) {
        if (b==64) controls[0]=controls[4]=controls[5]=controls[6]=controls[7]=0;
        i32 original[64];
        for (int n=0;n<64;++n) {
            const int v=(n<32 ? n-16 : 48-n);
            original[n]=left[n]=right[n]=v*(b<64 ? 17000000 : 769);
        }
        process(state,{scratch,buffer_words},left,right,controls);
        if (b>=192) {
            for (int n=0;n<64;++n) {
                if (left[n]!=original[n] || right[n]!=original[n]) return false;
            }
        }
    }
    return true;
}
}

int main() {
    if (!checkClean(true) || !checkClean(false) || !checkReturnToClean()) {
        std::puts("FAIL quiet Mix precision, stereo routing or layer release");
        return 1;
    }
    return 0;
}
