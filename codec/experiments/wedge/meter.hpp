// Development-only observer inside gale::multiscale. Never changes a
// predictor, reference, probability or output pixel. The raw input is
// used only to measure the error of decoder-available alternatives.
namespace wedge {
struct Stats {
    unsigned tiles=0, mixed=0, selected=0, soft=0;
    U64 pixels=0, baseline=0, alternate=0, reconstructed=0, bins=0, bytes=0;
    double range=0, price=0, credit=0, ideal=0;
};
struct Meter {
    std::ifstream original;
    std::unique_ptr<Picture> frame;
    Stats picture[7]{};
    int t=-1;
    size_t cursor=0;
    U32 range=0;
    void initialize(const char* path) {
        original.open(path,std::ios::binary|std::ios::ate);
        require(original && original.tellg()==std::streamoff(352*288*3/2*9),"expected nine CIF frames");
        frame=std::make_unique<Picture>(352,288);
    }
    void select(int index,bool interior) {
        t=-1;
        if(!frame || !interior) return;
        require(index>0 && index<8 && !wedge_span.active,"bad frame");
        t=index;
        original.seekg(std::streamoff(t*352*288*3/2));
        frame->read(original);
    }
    void open(const Reader& r) {
        if(!frame) return;
        require(t>=1 && !wedge_span.active,"nested block");
        wedge_span={true,0,0};
        cursor=r.cursor;
        range=r.range;
    }

    // Index 0..23: eight directed edge normals, three offsets.
    // Indices 24 and 25: quarter-weight and three-quarter-weight mixes.
    static int weight(int k,int x,int y,int n) {
        if(k>=24) return k==24?2:6;
        constexpr int nx[]{1,1,0,-1,-1,-1,0,1};
        constexpr int ny[]{0,1,1,1,0,-1,-1,-1};
        int distance=nx[k/3]*(2*x+1-n)+ny[k/3]*(2*y+1-n)-(k%3-1)*(n/2);
        return clamp(4+distance,0,8);
    }
    void close(const Reader& r,const Plane& out,const Picture& prev,const Picture& next,
               int x,int y,Motion m,int da,int db,const Byte* real,int n) {
        require(t>=1 && wedge_span.active && (n==16 || n==32),"invalid close");
        wedge_span.active=false;
        const double part=std::log2(double(range)/r.range);
        const double bits=8.*(r.cursor-cursor)+part;
        require(bits>=0 && std::abs(bits-wedge_span.bits)<1e-6,"span mismatch");
        // Reconstruct a missing vector deterministically, never search
        // against the original. Already mixed modes retain both vectors.
        if(m.mode==5) m.b=temporal(m.a,-db,da);
        if(m.mode==6) m.a=temporal(m.b,-da,db);
        int sse=0, rec=0;
        array<int,26> error{};
        auto square=[](int v){return v*v;};
        for(int j=0;j<n;j+=16) for(int i=0;i<n;i+=16) {
            Block a,b;
            fine_proj<16>(a,out,x+i,y+j,&prev,&next,0,{5,m.a,{}});
            fine_proj<16>(b,out,x+i,y+j,&prev,&next,0,{6,{},m.b});
            for(int dy=0;dy<16;++dy) for(int dx=0;dx<16;++dx) {
                const int xx=i+dx,yy=j+dy;
                const int u=a[16*dy+dx],v=b[16*dy+dx];
                const int q=frame->p[0].row(y+yy)[x+xx];
                const int baseline=m.mode==5?u:m.mode==6?v:(u+v+1)/2;
                require(real[yy*n+xx]==baseline,"not the coded predictor");
                sse+=square(q-baseline);
                rec+=square(q-out.row(y+yy)[x+xx]);
                for(int k=0;k<26;++k) {
                    int w=weight(k,xx,yy,n);
                    error[k]+=square(q-((u*w+v*(8-w)+4)>>3));
                }
            }
        }
        int k=int(std::min_element(error.begin(),error.end())-error.begin());
        const int best=min(sse,error[k]);
        auto& s=picture[t-1];
        ++s.tiles; s.mixed+=m.mode==7;
        s.pixels+=n*n; s.baseline+=sse; s.alternate+=best; s.reconstructed+=rec;
        s.bins+=wedge_span.bins; s.bytes+=r.cursor-cursor;
        s.range+=part; s.price+=wedge_span.bits;
        s.ideal+=max(0.,bits-5.);
        const double ratio=double(max(rec,sse)+n*n)/(max(rec,best)+n*n);
        const double predicted=min(bits,.5*n*n*std::log2(ratio));
        if(predicted>5.) {++s.selected;s.soft+=k<24;s.credit+=predicted-5.;}
    }
    void report() const {
        require(!wedge_span.active,"unfinished span");
        std::cout.precision(17);
        for(const auto& s:picture) {
            std::cout<<s.tiles<<' '<<s.mixed<<' '<<s.selected<<' '<<s.soft<<' '
                     <<s.pixels<<' '<<s.baseline<<' '<<s.alternate<<' '<<s.reconstructed<<' '
                     <<s.bins<<' '<<s.bytes<<' '<<s.range<<' '<<s.price<<' '
                     <<s.credit<<' '<<s.ideal<<'\n';
        }
    }
};
inline Meter observe;
} // namespace wedge
