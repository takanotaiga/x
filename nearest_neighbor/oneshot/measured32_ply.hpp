#pragma once
// Bounded PLY importer and deterministic holdout construction for one
// preregistered measurement. Not part of either nearest-neighbor API.
#include "binary32.hpp"
#include <charconv>
#include <random>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace measured {
using namespace xnn::binary32;
constexpr u32 seeds[]={482137,625871,906023};
constexpr std::size_t count=63;
constexpr u32 smallest=30021,largest=1000000;
[[noreturn]] inline void fail(const char* why) {throw std::runtime_error(why);}
inline u32 integer(std::string_view token) {
    u32 x;
    const auto [pos,ec]=std::from_chars(token.data(),token.data()+token.size(),x);
    if(ec!=std::errc{} || pos!=token.data()+token.size()) fail("invalid count");
    return x;
}
inline bool space(char c) {return c==' ' || c=='\t' || c=='\n' || c=='\r';}
struct Property {
    char type;
    unsigned size;
    int axis;
};
inline Property field(std::string_view kind,std::string_view name) {
    int axis=name=="x"?0:name=="y"?1:name=="z"?2:-1;
    if(kind=="float" || kind=="float32") return {'f',4,axis};
    if(kind=="double" || kind=="float64") return {'f',8,axis};
    if(axis>=0) fail("non-floating XYZ property");
    if(kind=="uchar" || kind=="uint8") return {'u',1,axis};
    if(kind=="char" || kind=="int8") return {'i',1,axis};
    if(kind=="ushort" || kind=="uint16") return {'u',2,axis};
    if(kind=="short" || kind=="int16") return {'i',2,axis};
    if(kind=="uint" || kind=="uint32") return {'u',4,axis};
    if(kind=="int" || kind=="int32") return {'i',4,axis};
    fail("unknown scalar type");
}
struct Cloud {
    std::string format;
    std::array<unsigned,3> width{};
    std::vector<Point> pts;
};
class Reader {
    std::string_view bytes;
    std::size_t pos=0;
    std::string line() {
        auto end=bytes.find('\n',pos);
        if(end==std::string_view::npos || end>65536 || end-pos>4096)
            fail("invalid or excessive header");
        auto v=bytes.substr(pos,end-pos);
        pos=end+1;
        if(v.ends_with('\r')) v.remove_suffix(1);
        return std::string(v);
    }
    std::string_view next() {
        while(pos<bytes.size() && space(bytes[pos])) ++pos;
        const auto start=pos;
        while(pos<bytes.size() && !space(bytes[pos])) ++pos;
        if(pos==start || pos-start>128) fail("invalid ASCII record");
        auto t=bytes.substr(start,pos-start);
        if(t.starts_with('+')) t.remove_prefix(1);
        if(t.empty()) fail("empty scalar");
        return t;
    }
    template<class T> static T number(std::string_view token) {
        T v;
        auto [p,ec]=std::from_chars(token.data(),token.data()+token.size(),v);
        if(ec!=std::errc{} || p!=token.data()+token.size()) fail("malformed ASCII scalar");
        return v;
    }
    static double scalar(Property f,std::string_view token) {
        if(f.type=='f') return f.size==4?double(number<float>(token)):number<double>(token);
        auto v=number<std::int64_t>(token);
        auto full=std::int64_t(1)<<(f.size*8);
        if(f.type=='u' ? v<0||v>=full : v< -full/2||v>=full/2) fail("attribute out of range");
        return 0;
    }
    double binary(Property f,bool little) {
        if(bytes.size()-pos<f.size) fail("short binary record");
        if(f.axis<0) {pos+=f.size;return 0;}
        u64 v=0;
        for(unsigned i=0;i<f.size;++i) {
            const auto b=static_cast<unsigned char>(bytes[pos++]);
            v|=u64(b)<<(8*(little?i:f.size-1-i));
        }
        return f.size==4?double(std::bit_cast<float>(u32(v))):std::bit_cast<double>(v);
    }
public:
    explicit Reader(std::string_view body):bytes(body) {}
    Cloud decode() {
        if(!detail::filtered_environment()) fail("requires ordinary nearest binary32/64 environment");
        if(line()!="ply") fail("not a PLY file");
        Cloud cloud;
        std::vector<Property> props;
        u32 n=0;
        bool vertex=false,element=false;
        for(;;) {
            std::istringstream stream(line());
            std::string cmd,a,b,extra;
            if(!(stream>>cmd)) fail("empty header directive");
            if(cmd=="comment" || cmd=="obj_info") continue;
            if(cmd=="end_header") {
                if(stream>>extra) fail("junk after header");
                break;
            }
            if(!(stream>>a>>b)) fail("short header directive");
            if(cmd=="format") {
                if(!cloud.format.empty() || b!="1.0" ||
                   (a!="ascii" && a!="binary_little_endian" && a!="binary_big_endian"))
                    fail("unsupported format");
                cloud.format=a;
            } else if(cmd=="element" && !cloud.format.empty()) {
                element=true;
                vertex=(a=="vertex");
                const auto size=integer(b);
                if(vertex) {
                    if(n || size<smallest || size>largest) fail("vertex count outside frozen range");
                    n=size;
                } else if(size) fail("nonempty non-vertex element");
            } else if(cmd=="property" && element) {
                if(a=="list") {
                    std::string t,name;
                    if(vertex || !(stream>>t>>name) || field(b,"").type=='f') fail("unsupported list");
                    (void)field(t,"");
                } else {
                    const auto f=field(a,vertex?b:"");
                    if(vertex) {
                        if(props.size()>=128) fail("too many vertex fields");
                        if(f.axis>=0) {
                            if(cloud.width[f.axis]) fail("repeated XYZ");
                            cloud.width[f.axis]=f.size*8;
                        }
                        props.push_back(f);
                    }
                }
            } else fail("unexpected header directive");
            if(stream>>extra) fail("header trailing token");
        }
        if(!n || !cloud.width[0] || !cloud.width[1] || !cloud.width[2]) fail("missing XYZ fields");
        cloud.pts.reserve(n);
        const bool ascii=cloud.format=="ascii",little=cloud.format=="binary_little_endian";
        for(u32 i=0;i<n;++i) {
            std::array<float,3> p{};
            for(auto f:props) {
                const auto value=ascii?scalar(f,next()):binary(f,little);
                if(f.axis<0) continue;
                if(!std::isfinite(value) || std::abs(value)>std::numeric_limits<float>::max())
                    fail("nonfinite or unrepresentable XYZ");
                p[f.axis]=float(value);
            }
            cloud.pts.push_back({p[0],p[1],p[2]});
        }
        while(pos<bytes.size() && space(bytes[pos])) ++pos;
        if(pos!=bytes.size()) fail("trailing PLY data");
        return cloud;
    }
};

inline u32 bounded(std::mt19937_64& rng,u32 n) {
    const auto limit=(u64(0)-n)%n;
    u64 x;
    do {x=rng();} while(x<limit);
    return u32(x%n);
}
using Key=std::array<u32,3>;
inline Key key(Point p) {
    auto code=[](float x){return x==0?0u:std::bit_cast<u32>(x);};
    return {code(p.x),code(p.y),code(p.z)};
}
struct Split {
    std::vector<Point> retained;
    std::vector<u32> source_id;
    std::array<Point,count> query{};
};
inline Split split(const std::vector<Point>& pts) {
    const auto n=u32(pts.size());
    if(n<smallest || n>largest) fail("invalid split size");
    Split out;
    out.retained.reserve(n-21);out.source_id.reserve(n-21);
    std::vector<Key> keys;
    keys.reserve(n);
    for(auto a:pts) keys.push_back(key(a));
    std::sort(keys.begin(),keys.end());
    std::array<Key,count> seen;
    std::vector<unsigned char> exclude(n);
    std::array<double,3> lo{},hi{};
    double extent=0;
    for(u32 f=0;f<3;++f) {
        if(f==1) {
            for(u32 i=0;i<n;++i) if(!exclude[i]) {
                out.retained.push_back(pts[i]);
                out.source_id.push_back(i);
                const auto [x,y,z]=pts[i];
                std::array<double,3> v={x,y,z};
                if(out.retained.size()==1) lo=hi=v;
                for(u32 k=0;k<3;++k) {
                    lo[k]=std::min(lo[k],v[k]);
                    hi[k]=std::max(hi[k],v[k]);
                }
            }
            if(out.retained.size()!=n-21) fail("bad holdout");
            for(u32 k=0;k<3;++k) {
                if(!(lo[k]<hi[k])) fail("empty axis extent");
                extent=std::max(extent,hi[k]-lo[k]);
            }
        }
        for(u32 s=0;s<3;++s) {
            std::mt19937_64 rng(seeds[s]+(u64(f+1)<<32));
            auto unit=[&] {return (double(rng()>>40)+.5)*0x1p-24;};
            for(u32 t=0;t<7;++t) {
                const auto j=7*s+t,idx=21*f+j;
                for(u32 attempt=0;;++attempt) {
                    if(attempt==4096) fail("query retry budget exceeded");
                    u32 id=0;
                    Point q{};
                    if(f==0) {
                        id=bounded(rng,n);
                        q=pts[id];
                        auto [a,b]=std::equal_range(keys.begin(),keys.end(),key(q));
                        if(b-a!=1) continue;
                    } else {
                        std::array<double,3> v{};
                        for(u32 k=0;k<3;++k) v[k]=lo[k]+(hi[k]-lo[k])*unit();
                        const auto axis=(j%6)/2;
                        if(f==2) {
                            const auto gap=extent*(.05+.20*unit());
                            v[axis]=(j%2)?hi[axis]+gap:lo[axis]-gap;
                            if(std::abs(v[axis])>std::numeric_limits<float>::max()) continue;
                        }
                        q={float(v[0]),float(v[1]),float(v[2])};
                        std::array<double,3> value={q.x,q.y,q.z};
                        bool good=true;
                        for(u32 k=0;k<3;++k) {
                            if(f==2 && k==axis)
                                good&=(j%2)?value[k]>hi[k]:value[k]<lo[k];
                            else good&=lo[k]<=value[k] && value[k]<=hi[k];
                        }
                        if(!good || std::binary_search(keys.begin(),keys.end(),key(q))) continue;
                    }
                    const auto candidate=key(q);
                    const auto end=seen.begin()+idx;
                    if(std::find(seen.begin(),end,candidate)!=end) continue;
                    seen[idx]=candidate;
                    out.query[idx]=q;
                    if(f==0) exclude[id]=1;
                    break;
                }
            }
        }
    }
    return out;
}
struct Columns {
    std::vector<float> x,y,z;
    explicit Columns(const std::vector<Point>& retained) {
        x.reserve(retained.size());y.reserve(retained.size());z.reserve(retained.size());
        for(const auto& p:retained) {x.push_back(p.x);y.push_back(p.y);z.push_back(p.z);}
    }
    View view() const {return {x,y,z};}
};
} // namespace measured
