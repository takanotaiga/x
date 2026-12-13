// Private experiment. Build against a patched private copy of the GAL8
// snapshot, never the active codec. This program does not accept GAL streams.
#include <sstream>
#define main frozen_gal8_cli
#include "gab8_impl.inc"
#undef main

namespace {
using namespace gale;
constexpr int group = 6;
constexpr U32 max_chunk = 32u<<20;

struct Index {
    Format fmt;
    bool bounded;
    std::vector<U32> offsets;

    explicit Index(Format f, int mode) : fmt(f), bounded(mode==1) {
        require((mode==0 || mode==1) && fmt.w<=1024 && fmt.h<=1024 && fmt.frames<=4096,
                "outside prototype limits");
        fmt.version=8;
        fmt.bound_anchors=bounded;
        fmt.check();
        offsets.resize(1+(fmt.frames+group-1)/group);
    }
    int chunks() const { return int(offsets.size())-1; }
    Format chunk(int i) const {
        Format part=fmt;
        part.frames=min(group,fmt.frames-i*group);
        return part;
    }
    std::string fields() const {
        std::ostringstream os;
        os.write("GAB8",4);
        for(int n : {fmt.w,fmt.h,fmt.frames,fmt.q,int(bounded),group}) put32(os,U32(n));
        for(auto pos:offsets) put32(os,pos);
        return os.str();
    }
    U32 crc() const {
        auto s=fields();
        return checksum(reinterpret_cast<const Byte*>(s.data()),s.size());
    }
    void write(std::ostream& out) const {
        auto s=fields();
        out.write(s.data(),std::streamsize(s.size()));
        put32(out,crc());
    }
    static Index read(std::istream& in) {
        char tag[4];
        in.read(tag,4);
        require(bool(in) && std::string_view(tag,4)=="GAB8","not a GAB8 stream");
        auto num=[&]() {
            U32 u=get32(in);
            require(u<=4096,"bad GAB8 field");
            return int(u);
        };
        Format f{num(),num(),num(),num()};
        Index idx(f,num());
        require(num()==group,"incompatible restart size");
        for(auto& pos:idx.offsets) pos=get32(in);
        require(get32(in)==idx.crc(),"bad index CRC");
        require(in.tellg()==std::streamoff(idx.offsets.front()),"invalid first offset");
        for(int i=0;i<idx.chunks();++i) {
            U32 a=idx.offsets[i], b=idx.offsets[i+1];
            require(b>a && b-a<=max_chunk,"bad chunk size");
        }
        in.seekg(0,std::ios::end);
        require(in.tellg()==std::streamoff(idx.offsets.back()),"wrong stream length");
        return idx;
    }
};

void encode(std::istream& in,std::ostream& out,Index idx) {
    idx.write(out); // reserve checked index, then fill after encoding
    for(int i=0;i<idx.chunks();++i) {
        Format part=idx.chunk(i);
        std::string raw(size_t(part.frame_bytes())*part.frames,'\0');
        in.read(raw.data(),std::streamsize(raw.size()));
        require(bool(in),"short source");
        std::istringstream src(raw);
        std::ostringstream sink;
        Sequence<true>(part,src,sink).run(); // reset state and references
        // Outer header supplies the format. Keep every frame packet,
        // including length, arithmetic coder initialization and CRC.
        auto all=sink.str();
        require(all.size()>16 && all.size()-16<=max_chunk,"chunk too large");
        auto pos=out.tellp();
        require(pos>=0 && pos<std::streamoff(1ULL<<32)-std::streamoff(all.size()),"file too large");
        idx.offsets[i]=U32(std::streamoff(pos));
        out.write(all.data()+16,std::streamsize(all.size()-16));
        require(bool(out),"short write");
    }
    require(in.peek()==std::char_traits<char>::eof(),"extra source bytes");
    idx.offsets.back()=U32(std::streamoff(out.tellp()));
    out.seekp(0);
    idx.write(out);
}

void decode(std::istream& in,std::ostream& out,int wanted) {
    Index idx=Index::read(in);
    require(wanted>=-1 && wanted<idx.fmt.frames,"frame out of range");
    const int first=wanted<0 ? 0 : wanted/group;
    const int last=wanted<0 ? idx.chunks() : first+1;
    for(int i=first;i<last;++i) {
        in.seekg(idx.offsets[i]);
        std::string bytes(idx.offsets[i+1]-idx.offsets[i],'\0');
        in.read(bytes.data(),std::streamsize(bytes.size()));
        require(bool(in),"short packet group");
        std::istringstream packets(bytes);
        std::ostringstream pictures;
        Format part=idx.chunk(i);
        Sequence<false>(part,packets,pictures).run();
        auto decoded=pictures.str();
        size_t stride=size_t(part.frame_bytes());
        require(decoded.size()==stride*part.frames,"wrong output length");
        auto offset=wanted<0 ? 0 : wanted%group*stride;
        out.write(decoded.data()+offset,std::streamsize(wanted<0 ? decoded.size() : stride));
        require(bool(out),"short output");
    }
}
} // namespace

int main(int argc,char** argv) {
    using namespace gale;
    try {
        bool enc=argc==9 && std::string_view(argv[1])=="encode";
        bool dec=argc==4 && std::string_view(argv[1])=="decode";
        bool seek=argc==5 && std::string_view(argv[1])=="frame";
        require(enc || dec || seek,"gab8 encode IN OUT W H N B MODE | decode IN OUT | frame IN OUT I");
        std::ifstream in(argv[2],std::ios::binary);
        require(bool(in) && !std::filesystem::exists(argv[3]),"input unavailable or output exists");
        std::ofstream out(argv[3],std::ios::binary);
        require(bool(out),"output unavailable");
        if(enc) {
            Format f{number(argv[4]),number(argv[5]),number(argv[6]),number(argv[7])};
            encode(in,out,Index(f,number(argv[8])));
        } else {
            int frame=seek ? number(argv[4]) : -1;
            require(!seek || frame>=0,"negative frame");
            decode(in,out,frame);
        }
        out.flush();
        require(bool(out),"flush failed");
        return 0;
    } catch(const std::exception& e) {
        std::cerr<<"gab8: "<<e.what()<<'\n';
        return 1;
    }
}
