// Optional L1 local lab, not a GAL stream profile. Build with -I pointing
// at the frozen unmodified xcodec.cpp copied as gal14.cpp.
#include "lap.h"
#include <iomanip>
#include <sstream>
#define main baseline_cli
#include "gal14.cpp"
#undef main

namespace local {
using namespace gale;
constexpr int width=3840,height=304,frames=33,area=width*height;
struct Unit {
    int x,y,scale,near,spatial,mode;
    Block pred;
};
using Group=std::vector<Unit>;
using All=array<Group,frames>;

All trace(std::istream& log) {
    All groups;
    std::vector<bool> seen(area/256*frames);
    while(log.peek()!=std::char_traits<char>::eof()) {
        Byte h[7];
        read_bytes(log,h,7);
        const int t=h[0],i=h[1],j=h[2];
        int scale=t%2?22:t%4?17:t%8?14:11;
        require(t<frames && i<width/16 && j<height/16 && h[3]==scale &&
                h[4]<8 && h[5]<2 && (h[6]==2 || h[6]==3),"bad frozen position");
        const size_t w=(t*(height/16)+j)*(width/16)+i;
        require(!seen[w],"duplicate unit"); seen[w]=true;
        Unit u{16*i,16*j,scale,h[4],h[5],h[6],{}};
        read_bytes(log,u.pred.data(),256);
        groups[t].push_back(u);
    }
    require(log.eof(),"failed trace read");
    return groups;
}

// Input and output use identical signed Q4 units. An 8-sample
// row/column has L1 norm <4 in either direction. The checked
// dequantized limit ensures inverse two-pass values <= 16*2^20.
template<bool inverse> void dct(const Coeff& src,Coeff& dst) {
    for(int y=0;y<8;++y) for(int x=0;x<8;++x) {
        std::int64_t sum=2048;
        for(int k=0;k<8;++k)
            sum+=std::int64_t(src[y*8+k])*(inverse?basis[k][x]:basis[x][k]);
        dst[8*x+y]=static_cast<int>(sum>>12);
    }
}

template<class IO>
void residual(IO& io,const Unit& u,int q,Plane& dst,const Plane* src,bool lapped) {
    int seed=u.near, step=q*u.scale;
    if(!lapped && u.mode==3) {
        multiscale::large(io,dst,src,0,0,u.pred,u.spatial,step,seed);
        return;
    }
    lap::Tile buf{};
    if constexpr(IO::encoding) if(lapped) {
        for(int i=0;i<256;++i)
            buf[i]=16*(int(src->pixels[i])-u.pred[i]);
        lap::apply(buf,false);
    }
    for(int y=0;y<16;y+=8) for(int x=0;x<16;x+=8) {
        int count=0;
        if(!lapped) {
            count=residual_code(io,dst,src,x,y,u.pred.data()+16*y+x,
                                u.spatial,0,step,seed);
        } else {
            Coeff a{},b;
            if constexpr(IO::encoding) {
                for(int j=0;j<8;++j) for(int i=0;i<8;++i)
                    a[8*j+i]=buf[16*(y+j)+x+i];
                dct<false>(a,b); dct<false>(b,a);
            }
            count=frequency(io,a,200+800*u.spatial,step,seed,lap::coeff_limit);
            dct<true>(a,b); dct<true>(b,a);
            for(int j=0;j<8;++j) for(int i=0;i<8;++i)
                buf[16*(y+j)+x+i]=a[8*j+i];
        }
        seed=(seed+min(7,int(std::bit_width(unsigned(count))))+1)/2;
    }
    if(lapped) {
        lap::apply(buf,true);
        for(int i=0;i<256;++i)
            dst.pixels[i]=Byte(clamp(int(u.pred[i])+((buf[i]+8)>>4),0,255));
    }
}

int selector(const Unit& u) { return 31000+(u.mode-2); }

int sse(const Plane& a,const Plane& b) {
    int total=0;
    for(int i=0;i<256;++i) {
        const int error=int(a.pixels[i])-b.pixels[i];
        total+=error*error;
    }
    return total;
}

struct Packet {
    std::string data;
    Bytes expected;
    array<int,2> selections{};
    double selector_bits=0;
    U64 squared_error=0;
};
double advance(const Writer& parent,const Writer& branch) {
    auto bytes=std::int64_t(branch.data.size()+branch.run)-std::int64_t(parent.run);
    return 8.0*bytes+std::log2(double(parent.range)/branch.range);
}

Packet encode(const Group& units,const Plane& frame,int q,bool option) {
    Packet packet;
    Models state;
    Writer out(state);
    Plane src(16,16),dst(16,16);
    for(const auto& u:units) {
        for(int r=0;r<16;++r)
            std::memcpy(src.row(r),frame.row(u.y+r)+u.x,16);
        bool choose=false;
        if(option) {
            auto test=[&](bool lap) {
                Models temp=state;
                Writer w(temp);
                w.low=out.low;w.range=out.range;w.run=out.run;w.pending=out.pending;
                w.bit(selector(u),lap);
                residual(w,u,q,dst,&src,lap);
                return sse(dst,src)+rd_lambda(q*u.scale)/256*advance(out,w);
            };
            const double incumbent=test(false);
            choose=test(true)<incumbent;
            const auto previous_bytes=out.data.size()+out.run;
            const auto previous_range=out.range;
            out.bit(selector(u),choose);
            packet.selector_bits+=8.*(out.data.size()+out.run-previous_bytes)
                    +std::log2(double(previous_range)/out.range);
            packet.selections[u.mode-2]+=choose;
        }
        residual(out,u,q,dst,&src,choose);
        packet.squared_error+=sse(src,dst);
        packet.expected.insert(packet.expected.end(),dst.pixels.begin(),dst.pixels.end());
    }
    std::ostringstream sink;
    out.finish(sink);
    packet.data=sink.str();
    require(packet.data.size()==8+out.data.size(),"framing size mismatch");
    return packet;
}

// No source, encoder pixels, or trial decisions are accessible here.
// The trace is shared predictor/geometry state: this is deliberately
// not a self-contained picture decoder.
Bytes decode(const Group& units,const std::string& data,int q,bool option) {
    Models state;
    std::istringstream source(data);
    Reader in(state,source,32u<<20);
    Plane dst(16,16);
    Bytes result;
    for(const auto& u:units) {
        bool choose=option && in.bit(selector(u),false);
        residual(in,u,q,dst,nullptr,choose);
        result.insert(result.end(),dst.pixels.begin(),dst.pixels.end());
    }
    in.finish();
    require(source.peek()==std::char_traits<char>::eof(),"trailing packet data");
    return result;
}
void study(const All& units,std::istream& raw) {
    std::cout<<std::setprecision(17);
    Plane frame(width,height);
    for(int t=0;t<frames;++t) {
        raw.seekg(std::streamoff(t)*area*3/2);
        frame.read(raw);
        for(int q:{20,24,28}) for(bool option:{false,true}) {
            auto p=encode(units[t],frame,q,option);
            Bytes recovered=decode(units[t],p.data,q,option);
            require(recovered==p.expected,"replay discrepancy");
            U64 distortion=0;
            size_t index=0;
            for(const auto& u:units[t]) for(int j=0;j<16;++j) for(int i=0;i<16;++i) {
                int e=int(frame.row(u.y+j)[u.x+i])-recovered[index++];
                distortion+=e*e;
            }
            require(distortion==p.squared_error && index==recovered.size(),"bad SSE");
            std::cout<<t<<' '<<q<<' '<<option<<' '<<units[t].size()<<' '<<p.data.size()
                     <<' '<<distortion<<' '<<p.selections[0]<<' '<<p.selections[1]
                     <<' '<<p.selector_bits<<' '
                     <<checksum(reinterpret_cast<const Byte*>(p.data.data()),p.data.size())
                     <<' '<<checksum(recovered.data(),recovered.size())<<'\n';
        }
    }
}
} // namespace local

int main(int argc,char** argv) {
    try {
        gale::require(argc==3,"local ORIGINAL.yuv PRIVATE.trace");
        std::ifstream raw(argv[1],std::ios::binary|std::ios::ate);
        std::ifstream trace(argv[2],std::ios::binary);
        gale::require(raw && trace && raw.tellg()==std::streamoff(local::area)*local::frames*3/2,
                      "raw or trace input invalid");
        auto units=local::trace(trace);
        local::study(units,raw);
        return 0;
    } catch(const std::exception& e) {
        std::cerr<<"local: "<<e.what()<<'\n';
        return 1;
    }
}
