// Test the reversible split independent of the lossy codec.
#define main splice_cli
#include "splice.cpp"
#undef main

#include <random>
template<int N> void check() {
    using namespace gale;
    std::mt19937 generator(93103+N);
    for(int t=0;t<2048;++t) {
        splice::Tile<N> v{};
        for(int y=0;y<N;++y) for(int x=0;x<N;++x) {
            int& s=v[N*y+x];
            if(t<4) s=4080-2720*t;
            else if(t<8) s=((t==4?x:t==5?y:t==6?x^y:x*y)&1)?4080:-4080;
            else if(t<8+N*N) s=(t-8==N*y+x)?4080:0;
            else s=int(generator()%8161)-4080;
        }
        auto before=v;
        splice::pyramid<N,false>(v);
        if(t<4) for(int i=0;i<N*N;++i)
            require(v[i]==((i/N<8 && i%N<8)?before[0]:0),"nonzero constant detail");
        splice::pyramid<N,true>(v);
        require(v==before,"split failed to roundtrip");
    }
    std::cout<<N<<": 2048 exact lifts\n";
}

int main() {
    check<16>();
    check<32>();
    return 0;
}
