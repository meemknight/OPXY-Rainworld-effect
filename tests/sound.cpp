#include "../fx.cpp"
#include <cstdio>
#include <cmath>
using namespace silt;
static opxy::i32 scratch[buffer_words], l[64],r[64], p[8];
static State s;
static void block() { process(s,{scratch,buffer_words},l,r,p); }
static bool check(bool ok, const char* message) { if(!ok) std::printf("FAIL %s\n",message); return ok; }
int main() {
    for (unsigned i=0;i<buffer_words;++i) scratch[i]=123456;
    p[1]=0x33333333; p[2]=0x40000000; p[4]=0; p[5]=0x7fffffff;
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
    initialize(s); p[0]=0; p[7]=0; p[3]=0x40000000; p[4]=0; p[5]=0x7fffffff;
    for(unsigned n=0;n<64;++n) l[n]=r[n]=0x10000000;
    block();
    if(!check(l[40]>0x0fff0000 && l[40]<0x10010000,"clean wet path gain")) return 1;
    // Full extended mix removes the original signal, retaining only the
    // processing difference. With all effects off, that difference is near
    // the 16-bit internal quantization floor.
    initialize(s); p[3]=0x7fffffff;
    for (unsigned n=0;n<64;++n) l[n]=r[n]=123456789;
    block();
    if(!check(std::abs(l[40])<150000,"200 mix must remove clean input")) return 1;
    // Midpoint keeps the previous 100% behavior.
    initialize(s); p[3]=0x40000000;
    for (unsigned n=0;n<64;++n) l[n]=r[n]=123456789;
    block();
    if(!check(std::abs(l[40]-123456789)<150000,"100 mix must preserve the processed signal")) return 1;
    // Noise adds a texture while preserving the original signal at zero.
    opxy::i32 clean[64];
    p[4]=0; initialize(s);
    for (unsigned b=0;b<20;++b) { for(unsigned n=0;n<64;++n) l[n]=r[n]=static_cast<opxy::i32>(400000000.0*std::sin((b*64+n)*0.43)); block(); }
    for(unsigned n=0;n<64;++n) clean[n]=l[n];
    p[4]=0x7fffffff; initialize(s);
    for (unsigned b=0;b<20;++b) { for(unsigned n=0;n<64;++n) l[n]=r[n]=static_cast<opxy::i32>(400000000.0*std::sin((b*64+n)*0.43)); block(); }
    bool noisy=false; for(unsigned n=0;n<64;++n) noisy |= l[n]!=clean[n];
    if(!check(noisy,"noise must add signal-dependent texture")) return 1;
    opxy::i32 high_noise[64]; for(unsigned n=0;n<64;++n) high_noise[n]=l[n];
    p[4]=0x40000000; initialize(s);
    for (unsigned b=0;b<20;++b) { for(unsigned n=0;n<64;++n) l[n]=r[n]=static_cast<opxy::i32>(400000000.0*std::sin((b*64+n)*0.43)); block(); }
    bool different=false; for(unsigned n=0;n<64;++n) different |= l[n]!=high_noise[n];
    if(!check(different,"noise values must change texture")) return 1;
    for(unsigned b=0;b<20;++b) { for(unsigned n=0;n<64;++n) l[n]=r[n]=0; block(); for(unsigned n=0;n<64;++n) if(!check(l[n]==0 && r[n]==0,"noise must stop with input")) return 1; }
    // A moderate setting must produce an audible-scale residual on a quiet
    // tone, rather than merely changing one or two integer samples.
    p[4]=773094113; initialize(s);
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
    // At full Noise, the added layer remains below the input on a steady
    // test tone while still producing a distinct texture.
    p[4]=0x7fffffff; initialize(s); signal_energy=0; residual_energy=0;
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
    // A high-frequency tone must change with sample-rate reduction and with
    // the independent residue control. Let the filters settle before comparing.
    opxy::i32 baseline[64];
    p[4]=0; p[5]=0x7fffffff; p[0]=p[6]=p[7]=0; p[3]=0x40000000;
    initialize(s);
    for (unsigned b=0;b<10;++b) { for(unsigned n=0;n<64;++n) l[n]=r[n]=static_cast<opxy::i32>(400000000.0*std::sin((b*64+n)*0.43)); block(); }
    for(unsigned n=0;n<64;++n) baseline[n]=l[n];
    initialize(s); p[5]=0x10000000;
    for (unsigned b=0;b<10;++b) { for(unsigned n=0;n<64;++n) l[n]=r[n]=static_cast<opxy::i32>(400000000.0*std::sin((b*64+n)*0.43)); block(); }
    bool rate_changes=false; for(unsigned n=0;n<64;++n) rate_changes |= l[n]!=baseline[n];
    if(!check(rate_changes,"rate control must alter waveform")) return 1;
    initialize(s); p[5]=0x7fffffff; p[0]=0x7fffffff;
    for (unsigned b=0;b<10;++b) { for(unsigned n=0;n<64;++n) l[n]=r[n]=static_cast<opxy::i32>(400000000.0*std::sin((b*64+n)*0.43)); block(); }
    bool alias_changes=false; for(unsigned n=0;n<64;++n) alias_changes |= l[n]!=baseline[n];
    if(!check(alias_changes,"alias control must alter waveform independently")) return 1;
    // Alias gain should scale linearly from half to full for a quiet input,
    // away from saturation. Compare the added layer against the same dry run.
    opxy::i32 half_alias[64], no_alias[64];
    p[1]=0x40000000; p[2]=0x7fffffff; p[3]=0x40000000;
    p[4]=p[6]=p[7]=0; p[5]=0x7fffffff;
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
    p[0]=0x7fffffff; p[1]=0; initialize(s);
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
    p[0]=p[5]=0x7fffffff; p[3]=0x40000000; p[1]=1288490188; p[4]=p[6]=p[7]=0;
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
    initialize(s); p[0]=0; p[3]=0x7fffffff; p[4]=773094113;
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

    // An interior clock drifts slightly without moving the Rate phase.
    initialize(s); p[1]=0x40000000;
    const unsigned center=8000u*65536u/44100u;
    bool drifted=false;
    for(unsigned b=0;b<1024;++b) {
        const unsigned before=s.phase_alias;
        for(unsigned n=0;n<64;++n) l[n]=r[n]=0;
        block();
        int shift=static_cast<int>((s.phase_alias-before-64u*center+32768u)&65535u)-32768;
        drifted |= shift!=0;
        if(!check(std::abs(shift)<=64*static_cast<int>(center/400) && !s.phase_rate,"clock drift exceeds bounds or affects Rate")) return 1;
    }
    if(!check(drifted,"interior alias clock must drift")) return 1;
    return 0;
}
