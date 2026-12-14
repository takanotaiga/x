// Independent check of support pruning. Build with -I pointing at a private
// copy containing the patched xcodec.cpp. No encoded video required.
#define main fork_unused_cli
#include "xcodec.cpp"
#undef main
#include <iostream>

namespace {
using namespace gale;
using namespace gale::exact;

struct Count {
    static constexpr bool encoding = true;
    long long decisions = 0;
    bool fixed(int p0, bool b) {
        require(0 < p0 && p0 < 4096, "invalid probability");
        ++decisions;
        return b;
    }
};

void check(int p,int value,bool flip,Count& count,std::vector<int>& weights) {
    Row obs{};
    obs.base = p;
    const int d = value - p, mag = std::abs(d);
    Fork f(weights,obs,p,flip?-12:12,true,(p & 1),value & 31,p,value,{0,255,127,128});
    // Maintain the set of possible raw bytes, never a magnitude interval.
    array<int,256> live{};
    int size=256;
    for (int k=0;k<size;++k) live[k]=k;
    auto test=[&](int type,int split) {
        f.type=type;
        f.signing=type==4;
        f.split=split;
        auto branch=[&](int v) {
            return f.signing ? ((v<p)!=flip) : std::abs(v-p)>=split;
        };
        bool actual=branch(value);
        int keep=0;
        for (int k=0;k<size;++k) {
            int v=live[k];
            require(f.vote(v)==1+int(branch(v)), "wrong branch vote");
            if (branch(v)==actual) live[keep++]=v;
        }
        long long before=count.decisions;
        require(f.bit(count,1+(p*17+value*113)%4095,actual)==actual, "bad symbol");
        require(keep>0 && count.decisions-before==int(keep<size), "wrong pruning");
        size=keep;
    };
    test(0,1);
    if(mag) {
        test(1,2);
        if(mag>1) {
            int m=mag-1, bits=log2p(m)-1;
            for (int b=0;b<=bits && b<7;++b) test(2,1+(2<<b));
            for (int b=bits-1;b>=0;--b)
                test(3,1+((m>>(b+1))<<(b+1))+(1<<b));
        }
        test(4,0);
    }
    require(size==1 && live[0]==value, "ambiguous leaf");
}
} // namespace

int main() {
    std::vector<int> weights(5*16384);
    Count count;
    for (int p=0;p<256;++p)
        for(int v=0;v<256;++v)
            for (int f=0;f<2;++f) check(p,v,f,count,weights);
    std::cout<<"131072 paths checked, "<<count.decisions<<" non-implied forks\n";
}
