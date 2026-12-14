// Test the actual header against an independently recomputed 256-bin law.
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdlib>
using U32 = std::uint32_t;
using U64 = std::uint64_t;
using std::array;
using std::clamp;
using std::min;
using std::max;
struct Row { int base; array<int,15> x; };
#include "ring.h"

int main() {
    RingCDF::Histogram hist[3];
    int bins[3][256]{}, totals[3]{};
    for (int k=0;k<3;++k) {
        for (int i=0;i<11345*(k+1);++i) {
            int x=((i*127+23)^(i/57))&255;
            if (i%3==1) x=255;
            if (i%5==2) x=0;
            hist[k].add(x);
            ++bins[k][x];
            if (++totals[k]==8192) {
                totals[k]=0;
                for (auto& b:bins[k]) { b=(b+1)/2; totals[k]+=b; }
            }
            assert(hist[k].count()==totals[k]);
        }
    }
    for (int center=0;center<256;++center) for (int flip=0;flip<2;++flip) {
        RingCDF::View v(hist[0],hist[1],hist[2],center,flip);
        int count[3]{};
        for (int b=0;b<=256;++b) {
            constexpr auto unit=U64(RingCDF::unit);
            U64 p=(16*count[0]+b)*unit/(16*totals[0]+256);
            for (int j=1;j<3;++j) p=(count[j]*unit+256*p)/(totals[j]+256);
            assert(p==v.cdf(b));
            int bin=(flip?center-b:b-center)+256;
            for(int j=0;j<3;++j) count[j]+=bins[j][bin%256];
        }
    }
}
