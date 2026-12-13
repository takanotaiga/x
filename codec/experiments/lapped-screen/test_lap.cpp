#include "lap.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>

using lap::Tile;
using lap::Wide;
void check(bool v) { if(!v) throw std::runtime_error("seam test failed"); }
constexpr int max_sample=255*16;

// Independent floating-point check; all tested arguments and
// fractional denominators are exactly representable in binary64.
void scalar_ref(int* p) {
    int u=p[2]-p[1],v=p[3]-p[0];
    int m=static_cast<int>(std::floor((p[1]+p[2])/2.0));
    int n=static_cast<int>(std::floor((p[0]+p[3])/2.0));
    u+=int(std::round((242.0/1024)*v));
    v-=int(std::round((458.0/1024)*u));
    u+=int(std::round((242.0/1024)*v));
    p[0]=n-int(std::floor(v/2.0)); p[3]=p[0]+v;
    p[1]=m-int(std::floor(u/2.0)); p[2]=p[1]+u;
}
void trial(Tile a) {
    const auto b=a;
    lap::apply(a,false);
    for(int k=0;k<256;++k) {
        check(std::abs(Wide(a[k]))<=9*max_sample);
        if((k%16<6 || k%16>9) && (k/16<6 || k/16>9)) check(a[k]==b[k]);
    }
    lap::apply(a,true);
    check(a==b);
}
void limit_test(int v,bool undo) {
    Tile a{};
    a[6*16+9]=v;
    try { lap::apply(a,undo); }
    catch(const std::range_error&) { return; }
    throw std::runtime_error("bad input accepted");
}
int main() {
    check(lap::half(-3)==-2 && lap::half(3)==1);
    check(lap::rnd(-512)==-1 && lap::rnd(512)==1 && lap::rnd(-511)==0);
    // All four-sample combinations at extrema, odd parity and close to zero.
    constexpr int values[]={-4080,-4079,-256,-1,0,1,256,4079,4080};
    int count=0;
    for(int a:values) for(int b:values) for(int c:values) for(int d:values) {
        std::array<int,4> x{a,b,c,d};
        auto ref=x, orig=x;
        scalar_ref(ref.data());
        lap::line(x.data(),1,false);
        check(x==ref);
        lap::line(x.data(),1,true);
        check(x==orig);
        ++count;
    }
    // Sweep all sign patterns across the 4x4 seam intersection,
    // including worst admissible inverse-transform sample magnitudes.
    for(int mask=0;mask<65536;++mask) {
        Tile a{},extreme{};
        for(int j=0;j<16;++j) {
            int k=16*(6+j/4)+6+j%4, s=((mask>>j)&1)?1:-1;
            a[k]=max_sample*s;
            extreme[k]=lap::idct_limit*s;
        }
        trial(a);
        lap::apply(extreme,true);
        for(int x:extreme) check(std::abs(Wide(x))<=9*lap::idct_limit);
    }
    std::mt19937 rng(17419);
    for(int j=0;j<10000;++j) {
        Tile a{};
        for(int& v:a) v=int(rng()%(2*max_sample+1))-max_sample;
        trial(a);
    }
    for(bool inverse:{false,true}) {
        int n=inverse?lap::idct_limit:max_sample;
        limit_test(n+1,inverse); limit_test(-n-1,inverse);
        limit_test(std::numeric_limits<int>::min(),inverse);
        limit_test(std::numeric_limits<int>::max(),inverse);
    }
    std::cout<<"line cases "<<count<<", seam signs 65536, random tiles 10000, "
             <<"range rejections 8: pass\n";
}
