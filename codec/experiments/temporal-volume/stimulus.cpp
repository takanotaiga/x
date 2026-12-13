// T1 procedural stimuli only. No source frames, motion metadata or codec input.
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>

using U=std::uint32_t;
constexpr U hash(U x) {
    x=(x^(x>>16))*0x7feb352dU;
    x=(x^(x>>15))*0x846ca68bU;
    return x^(x>>16);
}
int value(int x,int y,U seed) {
    return int(hash(U(x)*0x9e3779b9U+U(y)*0x3912b875U+seed)>>24)-128;
}
// Coordinates in eighths of a luma pixel. All interpolation is integer.
int layer(int x,int y,U seed,int size) {
    const int n=8*size;
    const int i=(x+n*1024)/n-1024,j=(y+n*1024)/n-1024;
    int a=x-i*n,b=y-j*n;
    const int top=(n-a)*value(i,j,seed)+a*value(i+1,j,seed);
    const int bot=(n-a)*value(i,j+1,seed)+a*value(i+1,j+1,seed);
    return (top*(n-b)+bot*b)/(n*n);
}

int pixel(bool crossing,int p,int x,int y,int t) {
    int u=(p?16:8)*x+(p?4:0), v=(p?16:8)*y+(p?4:0);
    int ox=184-24*std::min(t,8-t),oy=44+2*t;
    const bool object=crossing && u>=ox*8 && u<(ox+96)*8 && v>=oy*8 && v<(oy+80)*8;
    u-=(object?ox:4*t)*8;v-=(object?oy:t)*8;
    u+=3;v+=5;
    const U seed=(crossing?0x39b723c3U:0x2a806a71U)+U(p)*117U+(object?99991U:0U);
    int texture=8*layer(u,v,seed,32)+6*layer(u,v,seed+1,11)
               +3*layer(u,v,seed+2,4)+2*layer(u,v,seed+3,1);
    int bias=object?(p==0?33:p==1?46:-44):0;
    int noise=int(hash(seed+U(1931*x+751*y)+U(t)*151997U)%5)-2;
    return std::clamp(128+bias+texture/(p?31:16)+noise,16,p?240:235);
}
int main(int argc,char** argv) {
    if(argc!=3 || (std::string_view(argv[1])!="A" && std::string_view(argv[1])!="B") ||
       std::filesystem::exists(argv[2])) return 2;
    std::ofstream out(argv[2],std::ios::binary);
    for(int t=0;t<9;++t) for(int p=0;p<3;++p)
        for(int y=0;y<(p?96:192);++y) for(int x=0;x<(p?160:320);++x)
            out.put(char(pixel(argv[1][0]=='B',p,x,y,t)));
    out.close();
    return out?0:1;
}
