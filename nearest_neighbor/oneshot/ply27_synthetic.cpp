// Synthetic-only benchmark. No filename arguments or dataset access.
// Build and protocol: PLY27_SYNTHETIC.md.
#include "ply27.hpp"
#include "measured32_digest.hpp"
#include "binary32_oracle.hpp"
#include <atomic>
#include <chrono>
#include <ctime>
#include <iostream>
#include <numeric>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace smoke {
using namespace ply27;
constexpr u32 n=342153;
constexpr u32 sites=n-21;
constexpr std::size_t byte_count=355+n*stride;
constexpr u32 trials=7;
constexpr const char* family[]={"surface","interior","exterior"};
constexpr const char* regime[]={"resident","warm","file"};

void require(bool b,const char* why) {
    if(!b) throw std::runtime_error(why);
}
struct Draw {
    std::mt19937_64 rng;
    explicit Draw(u64 seed):rng(seed) {}
    double unit() {return (double(rng()>>40)+.5)*0x1p-24;}
    Point get(u32 law) {
        for(u32 i=0;i<4096;++i) {
            const double a=unit()*2-1,b=unit()*2-1,c=unit()*2-1;
            const double r2=(a*a+b*b)+c*c;
            if(!(r2>0 && r2<=1)) continue;
            if(law==1) return {float(.9*a),float(.9*b),float(.9*c)};
            const double d=std::sqrt(r2),scale=law==0?1.:1.1+.9*unit();
            return {float((a/d)*scale),float((b/d)*scale),float((c/d)*scale)};
        }
        throw std::runtime_error("rejection budget");
    }
};
std::string hex(Digest digest) {
    std::ostringstream os;
    for(auto x:digest) os<<std::hex<<std::setw(8)<<std::setfill('0')<<x;
    return os.str();
}
struct Fixture {
    std::string bytes;
    Digest expected;
    Skip skip;
    std::array<Point,21> queries;
    std::vector<u32> ids;
    std::vector<float> x,y,z;
    Fixture() {
        const std::string a="ply\nformat binary_little_endian 1.0\ncomment synthetic ";
        const std::string b="\nelement vertex 342153\nproperty float x\nproperty float y\n"
            "property float z\nproperty uchar red\nproperty uchar green\nproperty uchar blue\n"
            "property float nx\nproperty float ny\nproperty float nz\nend_header\n";
        require(a.size()+b.size()<355,"header size");
        bytes.reserve(byte_count);
        bytes=a+std::string(355-a.size()-b.size(),'.')+b;
        std::vector<Point> source;
        std::vector<measured::Key> keys;
        source.reserve(n);keys.reserve(n);
        Draw data(1987381);
        for(u32 i=0;i<n;++i) {
            const auto p=data.get(0);
            source.push_back(p);
            keys.push_back(measured::key(p));
            measured::append(bytes,p.x);
            measured::append(bytes,p.y);
            measured::append(bytes,p.z);
            bytes.append(15,'\0');
        }
        require(bytes.size()==byte_count,"record length");
        expected=ply27::sha256(bytes);
        require(hex(expected)==measured::sha256(bytes),"source SHA disagreement");
        std::sort(keys.begin(),keys.end());
        std::mt19937_64 heldout(1987382);
        for(u32 i=0;i<skip.size();++i) {
            bool ok=false;
            for(u32 k=0;k<4096;++k) {
                auto j=measured::bounded(heldout,n);
                auto [first,last]=std::equal_range(keys.begin(),keys.end(),measured::key(source[j]));
                if(last-first!=1 || std::find(skip.begin(),skip.begin()+i,j)!=skip.begin()+i) continue;
                skip[i]=j;
                if(i<trials) queries[i]=source[j];
                ok=true;
                break;
            }
            require(ok,"holdout sampling budget");
        }
        std::sort(skip.begin(),skip.end());
        for(u32 law=1;law<=2;++law) {
            Draw qs(1987382+law);
            for(u32 t=0;t<trials;++t) {
                const auto p=qs.get(law);
                require(!std::binary_search(keys.begin(),keys.end(),measured::key(p)),"self query");
                queries[law*trials+t]=p;
            }
        }
        std::string ordered;
        for(u32 i=0;i<queries.size();++i) {
            for(u32 j=0;j<i;++j)
                require(measured::key(queries[i])!=measured::key(queries[j]),"repeated query");
            const auto p=queries[i];
            for(auto v:{p.x,p.y,p.z}) measured::append(ordered,v);
        }
        for(u32 s:skip) for(int j=0;j<4;++j) ordered.push_back(char(s>>(8*j)));
        ids.reserve(sites);x.reserve(sites);y.reserve(sites);z.reserve(sites);
        for(u32 i=0;i<n;++i) if(!std::binary_search(skip.begin(),skip.end(),i)) {
            ids.push_back(i);
            x.push_back(source[i].x);y.push_back(source[i].y);z.push_back(source[i].z);
        }
        require(ids.size()==sites,"retained shape");
        std::cout<<"source_sha256 "<<hex(expected)<<"\nqueries_skip_sha256 "<<measured::sha256(ordered)
                 <<"\nbytes "<<byte_count<<"\n";
    }
    Hit truth(Point q) const {
        auto h=oracle::brute({x,y,z},q);
        require(h.id<ids.size() && h.d2!=Distance{},"invalid oracle");
        h.id=ids[h.id];
        return h;
    }
};

// Read from only this process's newly-created synthetic file. No user
// path input. Verify the opened object matches the original inode.
struct Temp {
    char path[32]=".ply27-synthetic-XXXXXX";
    struct stat owner{};
    explicit Temp(std::string_view bytes) {
        int fd=mkstemp(path);
        require(fd>=0,"create synthetic file");
        try {
            while(!bytes.empty()) {
                const auto done=::write(fd,bytes.data(),bytes.size());
                if(done==-1 && errno==EINTR) continue;
                require(done>0,"synthetic write");
                bytes.remove_prefix(std::size_t(done));
            }
            require(::fsync(fd)==0 && ::fstat(fd,&owner)==0,"sync fixture");
            const int rc=::close(fd);
            fd=-1;
            require(rc==0,"close write");
        } catch(...) {
            if(fd>=0) ::close(fd);
            ::unlink(path);
            throw;
        }
    }
    Temp(const Temp&)=delete;
    ~Temp(){::unlink(path);}
    std::unique_ptr<char[]> read_all() const {
        int fd=::open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
        require(fd>=0,"reopen synthetic file");
        try {
            struct stat st{};
            require(::fstat(fd,&st)==0 && st.st_size==off_t(byte_count) &&
                    st.st_dev==owner.st_dev && st.st_ino==owner.st_ino,"file identity/size");
            auto buffer=std::make_unique_for_overwrite<char[]>(byte_count);
            std::size_t pos=0;
            while(pos<byte_count) {
                auto got=::read(fd,buffer.get()+pos,byte_count-pos);
                if(got<0 && errno==EINTR) continue;
                require(got>0,"short read");
                pos+=std::size_t(got);
            }
            char extra;
            ssize_t remain;
            do {remain=::read(fd,&extra,1);} while(remain<0 && errno==EINTR);
            const auto rc=::close(fd);
            fd=-1;
            require(remain==0 && rc==0,"file trailing/close");
            return buffer;
        } catch(...) {
            if(fd>=0) ::close(fd);
            throw;
        }
    }
};
using Solver=Hit(*)(std::string_view,const Digest&,Point,const Skip&);
constexpr struct Method {const char* name;Solver routine;u32 dynamic;} methods[]={
    {"fused4",first<Mode::fused4>,0},
    {"full16",first<Mode::full16>,0},
    {"cube16",first<Mode::cube16>,0},
    {"partial",first<Mode::partial>,0},
    {"cols_full",first<Mode::cols_full>,12*sites},
    {"cols_cube",first<Mode::cols_cube>,12*sites},
    {"cols_rivet",first<Mode::cols_rivet>,12*sites},
    {"tile_full",first<Mode::tile_full>,12*tile}
};
constexpr u32 total=std::size(methods);
using Timer=std::chrono::steady_clock;
auto stamp(){
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const auto t=Timer::now();
    std::atomic_signal_fence(std::memory_order_seq_cst);
    return t;
}
using Seven=std::array<u64,trials>;
u64 median(Seven a){std::sort(a.begin(),a.end());return a[trials/2];}
struct Times {
    Seven wall{},cpu{};
    template<class F> auto sample(u32 t,F call) {
        const auto c=std::clock();
        const auto begin=stamp();
        auto got=call();
        const auto end=stamp();
        cpu[t]=u64((std::clock()-c)*1e9/CLOCKS_PER_SEC);
        wall[t]=std::chrono::duration_cast<std::chrono::nanoseconds>(end-begin).count();
        require(wall[t]>0,"nonpositive time");
        return got;
    }
};

void run(){
    require(detail::filtered_environment(),"strict FP required");
    const Fixture fixture;
    const Temp file(fixture.bytes);
    std::vector<u64> body((128ull<<20)/sizeof(u64),1);
    volatile u64* scrub=body.data();
    auto condition=[&](u32 e) {
        if(e==1) {
            volatile const char* p=fixture.bytes.data();
            for(std::size_t i=0;i<fixture.bytes.size();i+=64) (void)p[i];
            (void)p[fixture.bytes.size()-1];
        } else {
            for(std::size_t j=0;j<body.size();j+=8) scrub[j]=scrub[j]+1;
        }
    };
    auto answer=[&](u32 k,u32 e,Point q) {
        if(e==2) {
            const auto filebytes=file.read_all();
            return methods[k].routine({filebytes.get(),byte_count},fixture.expected,q,fixture.skip);
        }
        return methods[k].routine(fixture.bytes,fixture.expected,q,fixture.skip);
    };
    std::ostringstream report;
    report<<"family regime method median_wall_ns median_cpu_ns wins7 dynamic_call_bytes\n";
    std::mt19937_64 rng(2093881);
    for(u32 f=0;f<3;++f) {
        std::array<std::array<Times,total>,3> times{};
        for(u32 t=0;t<trials;++t) {
            const auto index=f*trials+t;
            const auto q=fixture.queries[index];
            std::array<std::array<Hit,total>,3> hits{};
            for(u32 j=0;j<3;++j) {
                const auto e=(index+j)%3;
                std::array<u32,total> order{};
                std::iota(order.begin(),order.end(),0u);
                for(u32 i=total;i>1;--i) std::swap(order[i-1],order[measured::bounded(rng,i)]);
                for(auto k:order) {
                    condition(e);
                    hits[e][k]=times[e][k].sample(t,[&] {return answer(k,e,q);});
                }
            }
            const auto oracle=fixture.truth(q);
            for(const auto& set:hits)
                for(const auto& h:set) require(h==oracle,"exact result mismatch");
        }
        for(u32 e=0;e<3;++e) for(u32 k=0;k<total;++k) {
            const auto& r=times[e][k];
            u32 wins=0;
            for(u32 t=0;t<trials;++t) {
                bool win=true;
                for(u32 j=0;j<total;++j) if(j!=k) win&=r.wall[t]<times[e][j].wall[t];
                wins+=win;
            }
            report<<family[f]<<' '<<regime[e]<<' '<<methods[k].name<<' '
                  <<median(r.wall)<<' '<<median(r.cpu)<<' '<<wins<<' '
                  <<methods[k].dynamic+(e==2?byte_count:0)<<'\n';
        }
    }
    report<<"diagnostic median_wall_ns median_cpu_ns\n";
    for(u32 e=0;e<3;++e) {
        Times r;
        for(u32 t=0;t<trials;++t) {
            condition(e);
            if(e==2) {
                auto bytes=r.sample(t,[&]{return file.read_all();});
                require(ply27::sha256({bytes.get(),byte_count})==fixture.expected,"bad IO digest");
            } else {
                auto got=r.sample(t,[&]{return ply27::sha256(fixture.bytes);});
                require(got==fixture.expected,"bad digest");
            }
        }
        report<<(e==0?"hash_resident":e==1?"hash_warm":"open_read_close")
              <<' '<<median(r.wall)<<' '<<median(r.cpu)<<'\n';
    }
    std::cout<<report.str()<<"verified 504\n";
}
} // namespace smoke
int main(int argc,char**) try {
    if(argc!=1) throw std::invalid_argument("synthetic only; no arguments accepted");
    smoke::run();
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
