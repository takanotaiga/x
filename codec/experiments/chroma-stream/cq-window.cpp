// Laboratory only. Link the unmodified published GAL14 implementation.
#define main gale_entry
#include "gal14.cpp"
#undef main
#include <sstream>
#include <deque>
namespace cq {
using namespace gale;
using Channels=array<Plane,2>;
struct Input {
    Plane guide;
    Channels color;
    array<Channels,4> aligned;
};
void project(const Plane& src,const Plane& ref,const Channels& uv,Channels& out) {
    // Use half-pel seeds from reconstructed luma. Refine at quarter
    // then eighth precision; tie-breaking follows integer search order.
    out={Plane(src.w,src.h),Plane(src.w,src.h)};
    auto g=global_motion(src,ref);
    Vec global{g[0],g[1]};
    Seeds seed;
    seed.fit(src,ref,global);
    std::vector<Vec> up((src.w+15)/16);
    for(int y=0;y<src.h;y+=16) {
        Vec left;
        for(int x=0;x<src.w;x+=16) {
            Vec extra=seed.get(x,y);
            Vec est=x&&y?med(left,up[x/16],extra):x?left:up[x/16];
            auto base=search(src,ref,x,y,est,global,2,&extra).mv;
            left=up[x/16]=base;
            Vec win{4*base.x,4*base.y};
            int best=1<<30;
            Block b{};
            auto trial=[&](Vec mv) {
                exact::fine_sample<16>(b,ref,x,y,mv);
                int d=sad16(b.data(),16,src.row(y)+x,src.stride);
                if(d>=best) return;
                best=d;win=mv;
            };
            trial(win);
            for(int d:{2,1}) {
                Vec c=win;
                for(int k=-1;k<=1;++k) for(int j=-1;j<=1;++j)
                    if(k || j) trial(c+Vec{d*j,d*k});
            }
            for(int p=0;p<2;++p) {
                exact::fine_sample<16>(b,uv[p],x,y,win);
                for(int j=0;j<16;++j) std::memcpy(out[p].row(y+j)+x,b.data()+j*16,16);
            }
        }
    }

}

Input read(std::istream& in,const Format& f,Plane* keep=nullptr) {
    Picture p(f.w,f.h);
    p.read(in);
    Plane y(f.w/2,f.h/2);
    auto& full=p.p[0];
    for(int j=0;j<y.h;++j) {
        auto a=full.row(2*j),b=full.row(2*j+1);
        for(int i=0;i<y.w;++i) y.row(j)[i]=Byte((a[2*i]+a[2*i+1]+b[2*i]+b[2*i+1]+2)/4);
        std::fill(y.row(j)+y.w,y.row(j)+y.stride,y.row(j)[y.w-1]);
    }
    for(int j=y.h;j<((y.h+15)&~15);++j) std::memcpy(y.row(j),y.row(y.h-1),y.stride);
    if(keep)*keep=std::move(p.p[0]);
    return {std::move(y),{std::move(p.p[1]),std::move(p.p[2])},{}};
}
constexpr int K=38;
using F=array<int,K>;
using Bank=array<F,4>;
int cls(int x,int y,const Input& r,int p,F& f) {
    const auto& a=r.color[p];int s=a.stride;
    const auto* c=a.row(y)+x;
    const auto* l=r.guide.row(y)+x;
    const auto* o=r.color[1-p].row(y)+x;
    const int z=c[0],le=std::abs(l[-1]-l[1])+std::abs(l[-s]-l[s]);
    int agg=0;
    auto clip=[](int a,int k){return clamp(a,-k,k);};
    auto lap=[&](const Byte* b){return b[-s]+b[s]+b[-1]+b[1]-4*b[0];};
    for(int k=0;k<4;++k) {
        const auto* q=r.aligned[k][p].row(y)+x;
        int d=q[0]-z;
        agg+=std::abs(d);
        f[k*5]=clip(d,1);f[k*5+1]=clip(d,4);f[k*5+2]=clip(d,16);
        f[k*5+3]=clip(4*d+lap(q),20);
        f[k*5+4]=clip(lap(q)-lap(c),10);
    }
    int gradient=std::abs(c[-1]-c[1])+std::abs(c[s]-c[-s]);
    f[20]=clip(lap(c),4);f[21]=clip(lap(c),14);f[22]=clip(lap(c),60);
    f[23]=clip(c[-s-1]+c[1-s]+c[s-1]+c[s+1]-4*z,18);
    f[24]=clip(c[1]+c[-1]-2*z,10);
    f[25]=clip(c[s]+c[-s]-2*z,10);
    f[26]=clip(x%8==0?c[-1]-z:x%8==7?c[1]-z:0,9);
    f[27]=clip(y%8==0?c[-s]-z:y%8==7?c[s]-z:0,9);
    int cov=0,var=0,bil=0,cc=0,oc=0;
    for(int d:{-s,-1,1,s,-s-1,-s+1,s-1,s+1}) {
        int a=c[d]-z,b=l[d]-int(l[0]),u=o[d]-int(o[0]);
        cov+=a*b;var+=b*b;cc+=a*u;oc+=u*u;
        if(std::abs(b)<5 && std::abs(u)<4) bil+=clip(a,4);
    }
    f[28]=clip(cov*lap(l)/(var+96),12);
    f[29]=clip(cc*lap(o)/(oc+16),12);
    f[30]=clip(bil,16);
    f[31]=clip(lap(l),24)*(p?1:-1);
    f[32]=clip(lap(o),12);
    f[33]=clip(z-128,22);
    f[34]=p?1:-1;
    f[35]=clip(lap(l),10);
    f[36]=clip(c[-1]+c[1]+c[-s]+c[s]-4*z,2);
    f[37]=1;
    return (le>10 || gradient>5)+2*(agg>9);
}
struct Fit {
    double matrix[K][K+1]{};
    double n=0;
    void train(const F& f,int d,double w) {
        n+=w;
        for(int i=0;i<K;++i) {
            double a=f[i]*w;
            for(int j=0;j<=i;++j) matrix[i][j]+=a*f[j];
            matrix[i][K]+=a*d;
        }
    }
    F solve(double scale) const {
        F out{};
        if(n<384)return out;
        double m[K][K+1]{};
        for(int i=0;i<K;++i) {
            for(int j=0;j<K;++j) m[i][j]=matrix[max(i,j)][min(i,j)];
            m[i][i]+=n*0.025+12;
            m[i][K]=matrix[i][K];
        }
        for(int i=0;i<K;++i) {
            double inv=1/m[i][i];
            for(int j=i;j<=K;++j)m[i][j]*=inv;
            for(int k=0;k<K;++k)if(k!=i){
                double a=m[k][i];
                for(int j=i;j<=K;++j)m[k][j]-=a*m[i][j];
            }
        }
        for(int i=0;i<K;++i)out[i]=clamp(int(std::round(256*scale*m[i][K])),-511,511);
        return out;
    }
};
template<class IO> void signal(IO& io,Bank& bank) {
    for(int i=0;i<4;++i) for(int j=0;j<K;++j) {
        auto& c=bank[i][j];
        if(io.bit(20+j,c!=0)){
            int a=magnitude(io,200+12*j,std::abs(c));
            require(a<=511,"invalid correction");
            c=sign(io,800+j,a,c);
        }else c=0;
    }
}
std::string packed(const Bank& bank) {
    Bank copy=bank;
    Models m;Writer writer(m);signal(writer,copy);
    std::ostringstream out;writer.finish(out);return out.str();
}
int enhance(int z,const F& f,const F& weight) {
    int delta=128;
    for(int i=0;i<K;++i)delta+=f[i]*weight[i];
    return clamp(z+(delta>>8),0,255);
}
Plane correct(const Input& v,int p,const Bank& bank) {
    Plane out=v.color[p];
    F f{};
    for(int y=1;y<out.h-1;++y) for(int x=1;x<out.w-1;++x) {
        int k=cls(x,y,v,p,f);
        out.row(y)[x]=Byte(enhance(out.row(y)[x],f,bank[k]));
    }
    return out;
}
struct Score {
    std::int64_t err=0;
    double structure=0;
    int windows=0;
    void score(const Plane& a,const Plane& b) {
        for(int y=0;y<a.h;++y) for(int x=0;x<a.w;++x){
            int v=a.row(y)[x]-b.row(y)[x];err+=v*v;
        }
        for(int y=0;y+8<=a.h;y+=4) for(int x=0;x+8<=a.w;x+=4){
            int s=0,t=0,r=0,ab=0;
            for(int j=y;j<y+8;++j)for(int i=x;i<x+8;++i) {
                int u=a.row(j)[i],v=b.row(j)[i];
                s+=u;t+=v;r+=u*u+v*v;ab+=u*v;
            }
            double c1=6.5025*64*64,c2=58.5225*64*63;
            structure+=(2.*s*t+c1)*(2.*(64*ab-s*t)+c2)/((s*s+t*t+c1)*(64*r-s*s-t*t+c2));
            ++windows;
        }
    }
    double value() const{return structure/max(1,windows);}
};

// Decoded pictures are never retained for longer than a five-frame
// window. Only the active center carries the aligned color planes.
struct Entry {
    Input frame;
    Plane luma;
};
class Window {
    std::deque<Entry> frames;
    size_t cursor=0;
    template<class Fn> void emit(Fn& visit) {
        Entry& e=frames[cursor];
        auto& r=e.frame;
        for(int k=0;k<4;++k) {
            int index=int(cursor)+(k%2?1:-1)*(1+k/2);
            if(index<0 || index>=int(frames.size()))r.aligned[k]=r.color;
            else {
                const auto& ref=frames[index].frame;
                project(r.guide,ref.guide,ref.color,r.aligned[k]);
            }
        }
        visit(e);
        r.aligned={};
        e.luma={};
        if(cursor==2)frames.pop_front();
        else ++cursor;
    }
public:
    template<class Fn> void push(Entry e,Fn& visit) {
        frames.push_back(std::move(e));
        require(frames.size()<=5,"too many queued pictures");
        if(cursor+2<frames.size())emit(visit);
    }
    template<class Fn> void finish(Fn& visit) {
        while(cursor<frames.size())emit(visit);
    }
};
template<class Fn> void pass(std::istream& rec,std::istream& raw,const Format& fmt,Fn visit) {
    rec.clear();rec.seekg(0);
    raw.clear();raw.seekg(0);
    Window frames;
    auto evaluate=[&](const Entry& e){
        auto source=read(raw,fmt);
        visit(e.frame,source.color);
    };
    for(int t=0;t<fmt.frames;++t)frames.push({read(rec,fmt),{}},evaluate);
    frames.finish(evaluate);
    require(rec.peek()==std::char_traits<char>::eof() && raw.peek()==std::char_traits<char>::eof(),
            "wrong frame count");
}
Bank train(std::istream& rec,std::istream& raw,const Format& fmt,int bytes) {
    array<array<Fit,4>,2> fit{};
    int stride=max(1,int(U64(fmt.w)*fmt.h*fmt.frames/2/280000)|1);
    int pos=0;
    pass(rec,raw,fmt,[&](const Input& r,const Channels& source){
        for(int p=0;p<2;++p) {
            const auto& a=source[p];
            const auto& b=r.color[p];
            for(int i=pos;i<a.w*a.h;i+=stride){
                int x=i%a.w,y=i/a.w;
                if(x<4 || x+4>=a.w || y<4 || y+4>=a.h) continue;
                F f{};int k=cls(x,y,r,p,f);
                int s=0,t=0,v=0;
                for(int j=y-4;j<y+4;++j) for(int l=x-4;l<x+4;++l) {
                    int d=a.row(j)[l],e=b.row(j)[l];
                    s+=d;t+=e;v+=d*d+e*e;
                }
                double variance=(64*v-s*s-t*t)/(64.*63.);
                int d=a.row(y)[x]-b.row(y)[x];
                fit[0][k].train(f,d,1);
                fit[1][k].train(f,d,0.25+120/(variance+58.5225));
            }
            pos=(pos+17)%stride;
        }

    });
    struct Trial {Bank model;size_t overhead;Score scores;};
    std::vector<Trial> trials;
    for(auto [method,gain]:array<std::pair<int,double>,4>{{{0,1.0},{1,0.85},{1,1.0},{1,1.15}}}) {
        Bank model;
        for(int k=0;k<4;++k)model[k]=fit[method][k].solve(gain);
        auto overhead=12+packed(model).size();
        if(overhead*100<=size_t(bytes))trials.push_back({model,overhead,{}});
    }
    Score baseline;
    pass(rec,raw,fmt,[&](const Input& r,const Channels& source){
        for(int p=0;p<2;++p) {
            baseline.score(source[p],r.color[p]);
            for(auto& t:trials)t.scores.score(source[p],correct(r,p,t.model));
        }
    });
    Bank best{};double top=0;
    for(const auto& t:trials){
        double delta=(t.scores.value()-baseline.value())/3;
        double quality=delta-0.025*(double(t.overhead)/bytes);
        if(t.scores.err<=baseline.err && quality>top){top=quality;best=t.model;}
    }
    return best;
}
class FrameBuffer final:public std::streambuf {
    class View final:public std::streambuf {
    public:
        View(char* data,size_t n){setg(data,data,data+n);}
    };
    Format format;
    std::ostream& output;
    Bank bank;
    Window frames;
    std::vector<char> buffer;
    size_t used=0;
    int n=0;
    void render(const Entry& e) const {
        e.luma.write(output);
        for(int p=0;p<2;++p)correct(e.frame,p,bank).write(output);
    }
    std::streamsize xsputn(const char* data,std::streamsize bytes) override {
        const auto total=bytes;
        while(bytes>0) {
            auto amount=min(size_t(bytes),buffer.size()-used);
            std::memcpy(buffer.data()+used,data,amount);
            data+=amount;used+=amount;bytes-=std::streamsize(amount);
            if(used==buffer.size()) {
                require(n<format.frames,"unexpected picture");
                View view(buffer.data(),buffer.size());
                std::istream stream(&view);
                Entry e;
                e.frame=read(stream,format,&e.luma);
                auto sink=[this](const Entry& frame){render(frame);};
                frames.push(std::move(e),sink);
                ++n;
                used=0;
            }
        }
        return total;
    }
public:
    FrameBuffer(Format f,std::ostream& out,const Bank& model):
        format(f),output(out),bank(model),buffer(f.frame_bytes()) {}
    void finish(){
        require(!used && n==format.frames,"incomplete decoded sequence");
        auto sink=[this](const Entry& frame){render(frame);};
        frames.finish(sink);
    }
};
// The encapsulated compressed file is checksummed and copied with
// a fixed-size transfer buffer rather than retained for either pass.
U32 transfer(std::istream& in,U32 size,std::ostream* out=nullptr) {
    constexpr auto table=[]{
        array<U32,256> t{};
        for(U32 i=0;i<256;++i){
            U32 v=i;
            for(int j=0;j<8;++j)v=v>>1 ^ (0xedb88320U & -(v&1U));
            t[i]=v;
        }
        return t;
    }();
    array<Byte,65536> block;
    U32 crc=~U32{};
    while(size){
        U32 amount=min(size,U32(block.size()));
        read_bytes(in,block.data(),amount);
        for(U32 i=0;i<amount;++i)crc=table[(crc^block[i])&255]^(crc>>8);
        if(out)write_bytes(*out,block.data(),amount);
        size-=amount;
    }
    require(in.peek()==std::char_traits<char>::eof(),"wrong base length");
    return ~crc;
}
int main(int argc,char** argv){
    const bool large=argc>1 && std::string_view(argv[1])=="--large";
    if(large){--argc;++argv;}
    const bool fit=argc==6 && std::string_view(argv[1])=="fit";
    const bool extract=argc==4 && std::string_view(argv[1])=="extract";
    require(fit||extract||(argc==4 && std::string_view(argv[1])=="decode"),
            "fit GAL14.x DECODED.yuv SOURCE.yuv OUT.cqa or decode/extract IN.cqa OUT");
    require(!std::filesystem::exists(argv[argc-1]) &&
            !std::filesystem::is_symlink(argv[argc-1]),"output must be new");
    std::ifstream in(argv[2],std::ios::binary|std::ios::ate);
    require(bool(in) && in.tellg()>=16 && in.tellg()<=100000000,"file length");
    U32 n=U32(in.tellg());in.seekg(0);
    Bank bank{};
    U32 check=0;
    if(!fit) {
        require(get32(in)==0x01415143,"bad capsule magic");
        n=get32(in);check=get32(in);
        require(n>=16 && n<=100000000,"invalid base length");
        Models context;Reader r(context,in,16384);signal(r,bank);r.finish();
    }
    auto start=in.tellg();
    U32 crc=transfer(in,n);
    require(fit||check==crc,"base CRC mismatch");
    in.clear();in.seekg(start);
    Format fmt=Format::read(in);
    // Only the streaming prototype may opt into 1.25 GiB total
    // decoded I420, independently bounded to 8.3 MP per picture.
    const U64 limit=large ? 1280ull*1024*1024 : 80000000;
    require(fmt.version==14 && U64(fmt.frames)*fmt.frame_bytes()<=limit &&
            (!large || U64(fmt.w)*fmt.h<=8300000) &&
            fmt.w>=32 && fmt.h>=32,"outside bounded GAL14 admission");
    if(fit) {
        std::ifstream decoded(argv[3],std::ios::binary),raw(argv[4],std::ios::binary);
        bank=train(decoded,raw,fmt,int(n));
    }
    std::ofstream out(argv[argc-1],std::ios::binary);
    require(bool(out),"output unavailable");
    if(fit || extract) {
        if(fit) {
            put32(out,0x01415143);put32(out,n);put32(out,crc);
            out<<packed(bank);
        }
        in.clear();in.seekg(start);
        require(transfer(in,n,&out)==crc,"input changed during processing");
    } else {
        FrameBuffer frames(fmt,out,bank);
        std::ostream sink(&frames);
        sink.exceptions(std::ios::badbit|std::ios::failbit);
        Sequence<false>(fmt,in,sink).run();
        frames.finish();
    }
    out.flush();
    require(bool(out),"output failed");
    return 0;
}
}
int main(int argc,char** argv) {
    try{return cq::main(argc,argv);}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
