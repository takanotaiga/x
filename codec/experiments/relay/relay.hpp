// Diagnostic included after Replay inside namespace gale.
// No changes to the decoder, emitter, contexts, or pixel buffers.
namespace relay {
struct Mark {
    size_t cursor=0;
    U32 range=1;
    double price=0;
    Mark(Replay& r):cursor(r.input.cursor),range(r.input.range),price(r.price) {}
    template<class IO> Mark(IO&) {}
    double since(const Mark& a) const {
        require(cursor>=a.cursor,"reversed span");
        double d=8.*(cursor-a.cursor)+std::log2(double(a.range)/range);
        require(d>=0 && std::abs(price-a.price-d)<1e-5,"relay span mismatch");
        return d;
    }
};

struct Features {int sum=0,lo=255,hi=0;};
struct Region {
    static constexpr int start[3]{0,1024,1280};
    array<Byte,1536> pixels;
    array<array<Features,3>,10> feature;
    int frame=-1;
    static int offset(int i,int p) {
        if(i==9) return start[p];
        int step=p?4:8;
        return start[p]+step*(i%3+(i/3)*(32>>int(p!=0)));
    }
    void put(const Picture& src,int x,int y,int t) {
        frame=t;
        for(int p=0;p<3;++p) {
            int shift=p!=0,edge=32>>shift;
            for(int j=0;j<edge;++j)
                std::memcpy(pixels.data()+start[p]+j*edge,
                            src.p[p].row((y>>shift)+j)+(x>>shift),edge);
            for(int k=0;k<10;++k) {
                int n=k==9?edge:edge/2;
                Features f;
                for(int j=0;j<n;++j) for(int i=0;i<n;++i) {
                    int v=pixels[offset(k,p)+edge*j+i];
                    f.lo=min(f.lo,v);f.hi=max(f.hi,v);f.sum+=v;
                }
                feature[k][p]=f;
            }
        }
    }
};

struct Stats {
    U64 covered=0,eligible=0,tried=0,pooled=0,strict=0,selected=0,
        spatial=0,temporal=0,shifted=0,charge=0;
    double records=0,payload=0,optimistic=0,removed=0;
};
struct Meter {
    std::ifstream source;
    std::unique_ptr<Picture> raw;
    array<Region,512> cache;
    Stats stats[9][2]{};
    int inserted=0,frame=-1;
    static constexpr int order[9]{0,8,4,2,1,3,6,5,7};

    void open(const char* path) {
        source.open(path,std::ios::binary|std::ios::ate);
        require(source && source.tellg()==std::streamoff(352*288*3/2*9),"expected nine CIF pictures");
        raw=std::make_unique<Picture>(352,288);
    }
    void begin(int t) {
        if(!raw) return;
        require(inserted%99==0 && inserted/99<9 && t==order[inserted/99],"wrong decode order");
        frame=t;
        source.seekg(std::streamoff(t*352*288*3/2));
        raw->read(source);
    }
    void put(const Picture& decoded,int x,int y) {
        if(!raw) return;
        require(frame>=0 && x==32*(inserted%11) && y==32*((inserted/11)%9),"wrong region order");
        cache[inserted%512].put(decoded,x,y,frame);
        ++inserted;
    }
    // Integer constrained least squares: choose the nearest feasible
    // displacement to the exact mean. Ties go toward zero to shorten codes.
    static int delta(int v,int count,const Features& f) {
        int d=(std::abs(v)+(count-1)/2)/count;
        return clamp(v<0?-d:d,-f.lo,255-f.hi);
    }
    static int price(int d) {
        return 2*int(std::bit_width(unsigned(1+2*std::abs(d)-int(d<0))))-1;
    }

    template<int N>
    void inspect(Replay& io,const Mark& record,const Mark& payload,
                 const Picture& decoded,int x,int y,bool skip,int activity) {
        if(!raw) return;
        require(activity>=0 && activity<16 && frame>=0 && io.packed,"bad activity or frame");
        auto& s=stats[frame][N==32];
        ++s.covered;
        if(!inserted || skip) return;
        const Mark end(io);
        const double all=end.since(record), residual=end.since(payload);
        require(std::abs(all-payload.since(record)-residual)<1e-6,"non-additive pricing");
        ++s.eligible;s.records+=all;s.payload+=residual;

        int limit=0;
        array<int,3> totals{},allowed{};
        for(int p=0;p<3;++p) {
            int sh=p!=0,n=N>>sh;
            for(int j=0;j<n;++j) {
                const auto* a=raw->p[p].row((y>>sh)+j)+(x>>sh);
                const auto* b=decoded.p[p].row((y>>sh)+j)+(x>>sh);
                for(int i=0;i<n;++i) {
                    int e=int(a[i])-b[i];
                    totals[p]+=a[i];allowed[p]+=e*e;
                }
            }
            limit+=allowed[p];
        }

        int best=10000,id=-1,sub=-1;
        bool pooled=false,shifted=false;
        for(int h=0;h<min(inserted,512);++h) {
            const auto& entry=cache[h];
            require(entry.frame>=0,"uninitialized cache");
            for(int k=N==32?9:0;k<(N==32?10:9);++k) {
                ++s.tried;
                int left=limit,charge=9+4+(N==16?4:0);
                bool changed=false,strict=true;
                for(int p=0;p<3 && left>=0;++p) {
                    const int sh=p!=0,n=N>>sh;
                    const auto& f=entry.feature[k][p];
                    const int d=delta(totals[p]-f.sum,n*n,f);
                    changed|=d!=0;charge+=price(d);
                    int err=0;
                    const auto* top=entry.pixels.data()+Region::offset(k,p);
                    for(int j=0;j<n && err<=left;++j) {
                        const auto* ref=top+j*(32>>sh);
                        const auto* a=raw->p[p].row((y>>sh)+j)+(x>>sh);
                        for(int i=0;i<n;++i) {
                            int e=a[i]-int(ref[i])-d;
                            err+=e*e;
                        }
                    }
                    left-=err;
                    strict&=err<=allowed[p];
                }
                if(left<0) continue;
                pooled=true;
                if(strict && charge<best) {best=charge;id=h;sub=k;shifted=changed;}
            }
        }
        if(pooled) {++s.pooled;s.optimistic+=all;}
        if(id>=0) {
            ++s.strict;
            if(best<residual) {
                require((N==16 && sub>=0 && sub<9) || (N==32 && sub==9),"bad crop");
                ++s.selected;s.removed+=residual;s.charge+=best;
                s.shifted+=shifted;
                if(cache[id].frame==frame) ++s.spatial; else ++s.temporal;
            }
        }
    }
    void report() const {
        require(inserted==891,"incomplete cache");
        std::cout.precision(17);
        for(auto& group:stats) for(auto& s:group)
            std::cout<<s.covered<<' '<<s.eligible<<' '<<s.tried<<' '<<s.pooled<<' '
                     <<s.strict<<' '<<s.selected<<' '<<s.spatial<<' '<<s.temporal<<' '
                     <<s.shifted<<' '<<s.charge<<' '<<s.records<<' '<<s.payload<<' '
                     <<s.optimistic<<' '<<s.removed<<'\n';
    }
};
inline Meter meter;
} // namespace relay
