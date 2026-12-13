// Standalone differential test. Build twice, with and without
// -DXCODEC_PORTABLE. Neither this test nor the optional timing loop
// requires media, another codec or external libraries.
#define main gale_cli_not_invoked
#include "xcodec.cpp"
#undef main

#include <chrono>
#include <random>

namespace {
using namespace gale;

// Independent oracle: direct 6x6 convolution, without the codec's row
// buffer, centering, SIMD packing, or assumptions about padded borders.
template<int N> Block reference(const Plane& ref,int x,int y,Vec v) {
    static constexpr int taps[16][6]={
        {0,0,128,0,0,0}, {1,-6,128,7,-2,0}, {3,-11,125,15,-4,0},
        {3,-15,120,25,-6,1}, {4,-17,114,35,-9,1}, {4,-18,107,45,-11,1},
        {4,-19,99,56,-14,2}, {4,-19,89,67,-16,3}, {3,-17,78,78,-17,3},
        {3,-16,67,89,-19,4}, {2,-14,56,99,-19,4}, {1,-11,45,107,-18,4},
        {1,-9,35,114,-17,4}, {1,-6,25,120,-15,3}, {0,-4,15,125,-11,3},
        {0,-2,7,128,-6,1}
    };
    constexpr int phases=N==16?8:16;
    auto floor_div=[](int n){return n/phases-int(n%phases<0);};
    int ix=floor_div(v.x),iy=floor_div(v.y);
    auto a=taps[(v.x-ix*phases)*(16/phases)];
    auto b=taps[(v.y-iy*phases)*(16/phases)];
    Block result;
    result.fill(0xaa); // in particular, do not overwrite chroma padding
    for(int j=0;j<N;++j) for(int i=0;i<N;++i) {
        int sum=8192;
        for(int q=0;q<6;++q) for(int p=0;p<6;++p) {
            int col=clamp(x+i+ix+p-2,0,ref.w-1);
            int row=clamp(y+j+iy+q-2,0,ref.h-1);
            sum+=a[p]*b[q]*int(ref.row(row)[col]);
        }
        result[16*j+i]=Byte(clamp(sum/16384,0,255));
    }
    return result;
}

template<int N> void check() {
    std::mt19937 rng(31798);
    constexpr int phases=N==16?8:16;
    int count=0;
    U64 digest=14695981039346656037ULL;
    for(int w:{2,6,11,13,16,21,22,30,37,61,82,134}) {
        Plane r(w,(w*3+9)/2);
        for(int kind=0;kind<3;++kind) {
            for(auto& u:r.pixels)
                u=kind==0?Byte(rng()):kind==1?Byte((rng()&1)*255):Byte(255);
            for(int y=0;y<phases;++y) for(int x=0;x<phases;++x)
            for(int k:{-16,-1,2,3,5,9,w-N-3,w-N-2,w-1}) {
                Vec v{(k-16)*phases+x,(int(rng()%unsigned(r.h+16))-24)*phases+y};
                Block got;
                got.fill(0xaa);
                exact::fine_sample<N>(got,r,16,8,v);
                if(got!=reference<N>(r,16,8,v)) {
                    std::cerr<<"mismatch: N="<<N<<" width="<<w<<" kind="<<kind
                             <<" x="<<x<<" y="<<y<<" origin="<<k<<"\n";
                    fail("phase convolution mismatch");
                }
                for(auto u:got) digest=(digest^u)*1099511628211ULL;
                ++count;
            }
        }
    }
    std::cout<<"N="<<N<<" matched="<<count<<" FNV64="<<std::hex<<digest
             <<std::dec<<"\n";
}

template<int N> void time_kernel() {
    Plane p(1920,1080);
    std::mt19937 rng(113);
    for(auto& u:p.pixels) u=Byte(rng());
    for(int trial=0;trial<3;++trial) {
        auto start=std::chrono::steady_clock::now();
        U64 sum=0;
        for(int i=0;i<400000;++i) {
            Block b;
            Vec v{(i*7)%29-14,(i*13)%31-15};
            exact::fine_sample<N>(b,p,16+(i*31)%1856,16+(i*17)%1016,v);
            for(int y=0;y<N;++y) for(int x=0;x<N;++x) sum+=b[16*y+x];
        }
        double s=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
        std::cout<<"N="<<N<<" blocks=400000 time_s="<<s<<" sum="<<sum<<"\n";
    }
}
} // namespace

int main(int argc,char** argv) {
    try {
        check<16>();
        check<8>();
        if(argc==2 && std::string_view(argv[1])=="--time") {
            time_kernel<16>();
            time_kernel<8>();
        } else if(argc!=1) return 2;
        return 0;
    } catch(const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
