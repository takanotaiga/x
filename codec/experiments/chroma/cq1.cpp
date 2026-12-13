// Laboratory only. Link the unmodified published GAL14 implementation.
#define main gale_entry
#include "gal14.cpp"
#undef main
#include <sstream>
namespace cq {
using namespace gale;
using Channels=array<Plane,2>;
struct Input {
    Plane guide;
    Channels color;
    array<Channels,4> aligned;
};
using Frames=std::vector<Input>;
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

Input read(std::istream& in,const Format& f) {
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
    return {std::move(y),{std::move(p.p[1]),std::move(p.p[2])},{}};
}
Frames guides(std::istream& in,const Format& f) {
    Frames frames;
    for(int i=0;i<f.frames;++i) frames.push_back(read(in,f));
    require(in.peek()==std::char_traits<char>::eof(),"raw length mismatch");
    for(int i=0;i<f.frames;++i) {
        auto& r=frames[i];
        for(int k=0;k<4;++k) {
            int a=i+(k%2?1:-1)*(1+k/2);
            if(a<0 || a>=f.frames) r.aligned[k]=r.color;
            else project(r.guide,frames[a].guide,frames[a].color,r.aligned[k]);
        }
    }
    return frames;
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
Bank train(const Frames& rec,std::istream& raw,const Format& fmt,int bytes) {
    std::vector<Channels> source;
    array<array<Fit,4>,2> fit{};
    int stride=max(1,int(U64(fmt.w)*fmt.h*fmt.frames/2/280000)|1);
    int pos=0;
    for(const auto& r:rec) {
        source.push_back(read(raw,fmt).color);
        for(int p=0;p<2;++p) {
            const auto& a=source.back()[p];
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
    }
    require(raw.peek()==std::char_traits<char>::eof(),"bad source length");
    Score baseline;
    for(size_t i=0;i<rec.size();++i)for(int p=0;p<2;++p) baseline.score(source[i][p],rec[i].color[p]);
    Bank best{};double top=0;
    for(auto [method,gain]:array<std::pair<int,double>,4>{{{0,1.0},{1,0.85},{1,1.0},{1,1.15}}}) {
        Bank model;
        for(int k=0;k<4;++k)model[k]=fit[method][k].solve(gain);
        auto overhead=12+packed(model).size();
        if(overhead*100>size_t(bytes))continue;
        Score s;
        for(size_t i=0;i<rec.size();++i)for(int p=0;p<2;++p)s.score(source[i][p],correct(rec[i],p,model));
        double delta=(s.value()-baseline.value())/3;
        double rate=double(overhead)/bytes;
        double quality=delta-0.025*rate;
        std::cerr<<"trial "<<method<<" gain "<<gain<<" overhead "<<overhead<<" ssim_gain "<<delta<<" chroma_sse "<<s.err<<" baseline_sse "<<baseline.err<<'\n';
        if(s.err<=baseline.err && quality>top) {top=quality;best=model;}
    }
    return best;
}
int main(int argc,char** argv) {
    require((argc==6 && std::string_view(argv[1])=="fit") || (argc==4 && std::string_view(argv[1])=="decode"),"fit GAL14.x DECODED.yuv SOURCE.yuv OUTPUT.cqa or decode IN.cqa OUT.yuv");
    bool fit=argc==6;
    std::ifstream in(argv[2],std::ios::binary|std::ios::ate);
    require(bool(in) && in.tellg()>=16 && in.tellg()<=100000000,"invalid cap");
    U32 n=U32(in.tellg());
    in.seekg(0);
    Bank model{};
    U32 crc=0;
    if(!fit) {
        require(get32(in)==0x01415143,"bad experiment ID");
        n=get32(in);crc=get32(in);
        require(n>=16 && n<=100000000,"bad base length");
        Models context;Reader r(context,in,16384);signal(r,model);r.finish();
    }
    std::string payload(n,0);
    read_bytes(in,reinterpret_cast<Byte*>(payload.data()),n);
    require(in.peek()==std::char_traits<char>::eof(),"trailing material");
    auto h=checksum(reinterpret_cast<const Byte*>(payload.data()),n);
    require(fit||crc==h,"capsule CRC");
    std::istringstream coded(payload);
    Format fmt=Format::read(coded);
    require(fmt.version==14 && U64(fmt.frames)*fmt.frame_bytes()<=80000000 && fmt.w>=32 && fmt.h>=32,"requires small GAL14");
    if(fit) {
        std::ifstream decoded(argv[3],std::ios::binary),raw(argv[4],std::ios::binary);
        auto planes=guides(decoded,fmt);
        model=train(planes,raw,fmt,int(n));
        std::ofstream out(argv[5],std::ios::binary);
        put32(out,0x01415143);put32(out,n);put32(out,h);
        out<<packed(model)<<payload;
        require(bool(out),"capsule output failed");
    } else {
        std::ostringstream pixels;
        Sequence<false>(fmt,coded,pixels).run();
        std::istringstream decoded(std::move(pixels).str());
        auto planes=guides(decoded,fmt);
        decoded.clear();decoded.seekg(0);
        std::ofstream out(argv[3],std::ios::binary);
        for(const auto& r:planes) {
            Picture base(fmt.w,fmt.h);base.read(decoded);
            base.p[0].write(out);
            for(int p=0;p<2;++p)correct(r,p,model).write(out);
        }
        require(bool(out),"decoder output failed");
    }
    return 0;
}
}
int main(int argc,char** argv){
    try{return cq::main(argc,argv);}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
