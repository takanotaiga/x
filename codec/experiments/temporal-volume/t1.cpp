// T1: a closed, synthetic GOP-only experiment. Not a GAL format extension.
#define main published_gal_main
#include "gal14.cpp"
#undef main
#include <sstream>
#include <random>
#include <tuple>
namespace t1 {
using namespace gale;
using std::vector;
using std::string;
using i64=std::int64_t;
using Frames=vector<Picture>;
constexpr int W=320,H=192,F=9,MAX_MV=128;
constexpr U32 raw_size=W*H*3/2*F;
constexpr int scales[]{11,22,17,22,14,22,17,22,11};
Frames blank(int n=F) {return Frames(n,Picture(W,H));}
int round_near(i64 n,int d) {return int((n+(n<0?-d/2:d/2))/d);}

// d is in half-luma pixels over four frame steps. Sampling on the
// eighth-luma or sixteenth-chroma grid uses the same integer numerator.
template<class Sample> int sample(int x,int y,int w,int h,int unit,Vec d,int delta,Sample get) {
    const int u=clamp(x*unit+delta*d.x,0,(w-1)*unit);
    const int v=clamp(y*unit+delta*d.y,0,(h-1)*unit);
    const int i=u/unit,j=v/unit,a=u%unit,b=v%unit;
    const int r=min(w-1,i+1),t=min(h-1,j+1);
    const i64 l=(unit-a)*i64(get(i,j))+a*i64(get(r,j));
    const i64 k=(unit-a)*i64(get(i,t))+a*i64(get(r,t));
    return round_near(l*(unit-b)+k*b,unit*unit);
}

struct Motion3 {
    Vec d{};
    int blend=0;
    bool operator==(const Motion3&) const=default;
};

struct Predictor {
    const Picture& left;
    const Picture& right;
    int operator()(int p,int x,int y,int t,Motion3 m) const {
        auto interp=[&](const Plane& z,int gap) {
            return sample(x,y,z.w,z.h,p?16:8,m.d,gap,
                          [&](int a,int b){return int(z.row(b)[a]);});
        };
        if(m.blend==1) return interp(left.p[p],-t);
        if(m.blend==2) return interp(right.p[p],4-t);
        return ((4-t)*interp(left.p[p],-t)+t*interp(right.p[p],4-t)+2)/4;
    }
};
using Signal=vector<int>;
using Triple=array<Signal,3>;
Triple zeros(int n) {return {Signal(n*n),Signal(n*n),Signal(n*n)};}

int warp(const Signal& a,int n,int i,int unit,Vec d,int gap) {
    return sample(i%n,i/n,n,n,unit,d,gap,[&](int x,int y){return a[y*n+x];});
}
// Plane order in memory: [1,2,3] or [H1,L2,H3]. No in-place
// operation reads from the array that it is currently modifying.
void lift(Triple& a,int n,int unit,Vec d,bool inverse) {
    auto details=[&](int sign) {
        for(int i=0;i<n*n;++i) for(int k:{0,2})
            a[k][i]+=sign*round_near(warp(a[1],n,i,unit,d,1-k),2);
    };
    auto middle=[&](int sign) {
        for(int i=0;i<n*n;++i)
            a[1][i]+=sign*round_near(warp(a[0],n,i,unit,d,-1)
                                    +warp(a[2],n,i,unit,d,1),3);
    };
    if(!inverse) {details(-1);middle(1);}
    else {middle(-1);details(1);}
}

// Separate inverse for verification: explicitly clamp each tap on an
// unclamped grid and use a different signed rounding implementation.
void reference_inverse(Triple& a,int n,int unit,Vec d) {
    auto rnd=[](i64 v,int q){return int((v<0?-1:1)*((std::abs(v)+q/2)/q));};
    auto shift=[&](const Signal& p,int i,int gap) {
        int x=(i%n)*unit+gap*d.x, y=(i/n)*unit+gap*d.y;
        const int fx=(x%unit+unit)%unit,fy=(y%unit+unit)%unit;
        i64 sum=0;
        for(int b=0;b<2;++b) for(int c=0;c<2;++c) {
            int j=clamp((y-fy)/unit+b,0,n-1),k=clamp((x-fx)/unit+c,0,n-1);
            sum+=i64(p[j*n+k])*(b?fy:unit-fy)*(c?fx:unit-fx);
        }
        return rnd(sum,unit*unit);
    };
    for(int i=0;i<n*n;++i)
        a[1][i]-=rnd(shift(a[0],i,-1)+shift(a[2],i,1),3);
    for(int i=0;i<n*n;++i) {
        a[0][i]+=rnd(shift(a[1],i,1),2);
        a[2][i]+=rnd(shift(a[1],i,-1),2);
    }
}
void self_test() {
    std::mt19937 gen(169);
    for(int n:{16,32,64}) for(int step:{8,16})
        for(Vec d:{Vec{-128,128},{127,-127},{-21,17},{1,-1},{0,0}}) {
            for(int r=0;r<5;++r) {
                Triple a=zeros(n);
                for(auto& p:a) for(int& v:p) v=r?int(gen()%511)-255:((gen()&1)?255:-255);
                auto old=a;
                lift(a,n,step,d,false);
                auto ref=a; reference_inverse(ref,n,step,d);
                lift(a,n,step,d,true);
                require(a==ref && a==old,"signed seam or inverse mismatch");
            }
        }
    Picture left(W,H),right(W,H);
    for(int p=0;p<3;++p) {
        left.p[p].pixels.assign(left.p[p].pixels.size(),29);
        right.p[p].pixels.assign(right.p[p].pixels.size(),213);
        for(int t=1;t<=3;++t) for(int m=0;m<3;++m)
            require(Predictor{left,right}(p,0,0,t,{{128,-128},m})==
                    (m==1?29:m==2?213:29+46*t),"occlusion class check");
    }
}

// Use 64-bit intermediates because the temporal lift extends the
// dynamic range of the ordinary signed 8-bit residual.
template<bool inverse,int shift> void transform(const Coeff& in,Coeff& out) {
    for(int y=0;y<8;++y) for(int x=0;x<8;++x) {
        i64 v=1<<(shift-1);
        for(int k=0;k<8;++k)
            v+=i64(in[y*8+k])*(inverse?basis[k][x]:basis[x][k]);
        out[x*8+y]=int(v>>shift);
    }
}
template<class IO> void band(IO& io,Signal& block,int n,int base,int step) {
    int near=0;
    for(int y=0;y<n;y+=8) for(int x=0;x<n;x+=8) {
        Coeff a{},b;
        if constexpr(IO::encoding) {
            for(int j=0;j<8;++j) for(int i=0;i<8;++i) a[8*j+i]=block[(y+j)*n+x+i];
            transform<false,8>(a,b); transform<false,12>(b,a);
        }
        const int count=frequency(io,a,base,step,near,150000);
        near=(near+min(7,int(std::bit_width(unsigned(count))))+1)/2;
        transform<true,12>(a,b); transform<true,16>(b,a);
        for(int j=0;j<8;++j) for(int i=0;i<8;++i) block[(y+j)*n+x+i]=a[8*j+i];
    }
}

struct Column {
    int x,y,n;
};
struct Grid {
    array<Vec,60> d{};
    Vec prior(Column c) const {
        const int u=c.x/32,v=c.y/32;
        auto at=[&](int x,int y) {return x>=0&&y>=0?d[y*10+x]:Vec{};};
        return med(at(u-1,v),at(u,v-1),at(u-1,v-1));
    }
    void set(Column c,Vec value) {
        for(int y=c.y;y<c.y+c.n;y+=32) for(int x=c.x;x<c.x+c.n;x+=32)
            d[(y/32)*10+x/32]=value;
    }
};

struct Window {
    Predictor pred;
    const Frames* src;
    int t0,q;
    template<class IO>
    U64 leaf(IO& io,Grid& field,Frames& rec,Column c,Motion3 m={},bool skip=false) const {
        m.d=vector_code(io,30100,field.prior(c),m.d);
        require(std::abs(m.d.x)<=MAX_MV && std::abs(m.d.y)<=MAX_MV,"volume MV exceeds limit");
        field.set(c,m.d);
        m.blend=io.bit(30010,m.blend!=0)?1+int(io.bit(30011,m.blend==2)):0;
        skip=io.bit(30020+m.blend,skip);
        U64 error=0;
        for(int p=0;p<3;++p) {
            const int div=p?2:1,unit=8*div,n=c.n/div,x=c.x/div,y=c.y/div;
            Triple predicted=zeros(n),a=zeros(n);
            for(int k=0;k<3;++k) for(int i=0;i<n*n;++i) {
                int xx=x+i%n,yy=y+i/n;
                predicted[k][i]=pred(p,xx,yy,k+1,m);
                if constexpr(IO::encoding)
                    if(!skip) a[k][i]=(*src)[t0+1+k].p[p].row(yy)[xx]-predicted[k][i];
            }
            if(!skip) {
                if constexpr(IO::encoding) lift(a,n,unit,m.d,false);
                for(int k:{1,0,2}) {
                    int step=q*(k==1?17:22);
                    if(p) step=max(12,(7*step+4)/8);
                    band(io,a[k],n,200+800*((p!=0)*2+(k!=1)),step);
                }
                if constexpr(IO::encoding) reference_inverse(a,n,unit,m.d);
                else lift(a,n,unit,m.d,true);
            }
            for(int k=0;k<3;++k) for(int i=0;i<n*n;++i) {
                int xx=x+i%n,yy=y+i/n;
                const int v=clamp(predicted[k][i]+a[k][i],0,255);
                rec[k].p[p].row(yy)[xx]=Byte(v);
                if constexpr(IO::encoding) {
                    const int e=v-(*src)[t0+1+k].p[p].row(yy)[xx];
                    error+=U64(e*e);
                }
            }
        }
        return error;
    }
    array<Motion3,2> shortlist(Column c,Vec global,Vec prior) const {
        struct Trial { Motion3 m; int cost; };
        vector<Trial> proposals;
        auto offer=[&](Vec d) {
            if(std::abs(d.x)>MAX_MV || std::abs(d.y)>MAX_MV) return;
            for(auto& a:proposals) if(a.m.d==d) return;
            for(int k=0;k<3;++k) {
                Motion3 m{d,k};
                int cost=0;
                for(int t=1;t<=3;++t) for(int y=c.y;y<c.y+c.n;y+=4)
                    for(int x=c.x;x<c.x+c.n;x+=4)
                        cost+=std::abs(int((*src)[t0+t].p[0].row(y)[x])-pred(0,x,y,t,m));
                proposals.push_back({m,cost});
            }
        };
        auto better=[](const Trial& a,const Trial& b){return a.cost<b.cost;};
        offer({});offer(prior);offer(global);
        for(int step:{32,16,8,4,2,1}) {
            Vec d=std::min_element(proposals.begin(),proposals.end(),better)->m.d;
            for(int dy=-step;dy<=step;dy+=step) for(int dx=-step;dx<=step;dx+=step)
                if(dx || dy) offer({d.x+dx,d.y+dy});
        }
        std::stable_sort(proposals.begin(),proposals.end(),better);
        return {proposals[0].m,proposals[1].m};
    }
};

// Copy a complete trial, including the range coder's pending bytes,
// models, previous displacement grid and reconstructed children.
struct Branch {
    Models model;
    Writer out{model};
    Grid field;
    Frames rec=blank(3);
    U64 error=0;
    Branch()=default;
    Branch(const Branch& src): model(src.model),field(src.field),rec(src.rec),error(src.error) {
        out.data=src.out.data;out.run=src.out.run;out.pending=src.out.pending;
        out.low=src.out.low;out.range=src.out.range;
    }
    double cost(int q) const {
        const double bits=8.*(out.data.size()+out.run)-std::log2(double(out.range));
        return error+rd_lambda(20*q)*bits/256;
    }
};
using State=std::unique_ptr<Branch>;
void pick(State& winner,State trial,int q) {
    if(!winner || trial->cost(q)<winner->cost(q)) winner=std::move(trial);
}
State choose(const Window& a,const Branch& start,Column c,Vec global) {
    State best;
    for(auto m:a.shortlist(c,global,start.field.prior(c))) for(bool skip:{true,false}) {
        auto next=std::make_unique<Branch>(start);
        next->error+=a.leaf(next->out,next->field,next->rec,c,m,skip);
        pick(best,std::move(next),a.q);
    }
    return best;
}
array<Column,4> children(int x,int y) {
    return {Column{x,y,32},{x+32,y,32},{x,y+32,32},{x+32,y+32,32}};
}
struct Pack {string bytes;Frames rec;};
Pack volume(const Window& a) {
    auto mv=global_motion(a.pred.left.p[0],a.pred.right.p[0]);
    Vec d{mv[0],mv[1]};
    State keep=std::make_unique<Branch>();
    for(int y=0;y<H;y+=64) for(int x=0;x<W;x+=64) {
        auto split=std::make_unique<Branch>(*keep);
        keep->out.bit(30000,false);
        keep=choose(a,*keep,{x,y,64},d);
        split->out.bit(30000,true);
        for(auto child:children(x,y)) split=choose(a,*split,child,d);
        pick(keep,std::move(split),a.q);
    }
    std::ostringstream stream;
    keep->out.finish(stream);
    return {stream.str(),std::move(keep->rec)};
}
Frames read_volume(const Window& a,std::istream& stream) {
    Models models; Reader in(models,stream,4<<20);
    Grid field;
    Frames rec=blank(3);
    for(int y=0;y<H;y+=64) for(int x=0;x<W;x+=64) {
        if(in.bit(30000,false)) {
            for(auto c:children(x,y)) a.leaf(in,field,rec,c);
        } else a.leaf(in,field,rec,{x,y,64});
    }
    in.finish();
    return rec;
}

string pixels(const Frames& frames) {
    std::ostringstream out;
    for(const auto& frame:frames) frame.write(out);
    return out.str();
}
U64 squared(const string& a,const string& b) {
    require(a.size()==raw_size && b.size()==a.size(),"bad display length");
    U64 distortion=0;
    for(size_t i=0;i<a.size();++i) {
        int d=int(Byte(a[i]))-Byte(b[i]);
        distortion+=U64(d*d);
    }
    return distortion;
}
void put_frames(Frames& all,int start,const Frames& rec) {
    for(int k=0;k<3;++k) all[start+1+k]=rec[k];
}

// The first three packets of the unmodified 9-frame GOP are its
// independently reproducible coding anchors 0,8,4, in this order.
void anchors(std::istream& in,Frames& rec,int q) {
    EntropyPass pass;
    Models m;
    for(int t:{0,8,4}) {
        Reader r(m,in,raw_size);
        const Picture* prev=t?&rec[0]:nullptr;
        const Picture* next=t==4?&rec[8]:nullptr;
        pass.picture(r,rec[t],prev,next,t?t:1,t==4?4:1,q*scales[t],scales[t],true,nullptr);
    }
}

// Reset the ordinary coder and packed history both before a subtree.
// The encoder uses the published closed-loop picture search. It also
// checks the reset packed reconstruction before accepting the bytes.
Pack independent(const Frames& src,const Frames& full,int start,int q) {
    Models original,decoded;
    EntropyPass pass;
    Frames rec=blank(3),verify=blank(3);
    std::ostringstream bytes;
    for(int k:{1,0,2}) {
        const int step=scales[start+1+k];
        Writer out(original);
        const auto* a=k==2?&rec[1]:&full[start];
        const auto* b=k==0?&rec[1]:&full[start+4];
        const int gap=k==1?2:1;
        picture_code(out,rec[k],&src[start+1+k],a,b,gap,gap,q*step,11);
        std::ostringstream stream;
        out.finish(stream);
        std::istringstream is(stream.str());
        Reader r(decoded,is,raw_size);
        const auto* u=k==2?&verify[1]:&full[start];
        const auto* v=k==0?&verify[1]:&full[start+4];
        pass.picture(r,verify[k],u,v,gap,gap,q*step,step,false,&bytes);
    }
    require(pixels(rec)==pixels(verify),"reset packed mismatch");
    return {bytes.str(),std::move(rec)};
}
Frames read_independent(std::istream& in,const Frames& full,int start,int q) {
    Frames rec=blank(3);
    Models models;
    EntropyPass pass;
    for(int k:{1,0,2}) {
        int step=scales[start+1+k],gap=k==1?2:1;
        const auto* a=k==2?&rec[1]:&full[start];
        const auto* b=k==0?&rec[1]:&full[start+4];
        Reader r(models,in,raw_size);
        pass.picture(r,rec[k],a,b,gap,gap,q*step,step,true,nullptr);
    }
    return rec;
}

void header(std::ostream& out,int q,int mask) {
    Byte b[24]{'T','1','V','1',Byte(W&255),Byte(W>>8),Byte(H),0,F,Byte(q),1,Byte(mask),
               30,0,0,0,1,0,0,0,0,0,0,0};
    write_bytes(out,b,sizeof b);
    put32(out,checksum(b,sizeof b));
}
string display(std::istream& filters,const Frames& all,int q) {
    post::Window window;
    std::ostringstream output;
    for(const auto& f:all) window.show(f,filters,output,nullptr,q);
    window.finish(filters,output,nullptr,q);
    require(filters.peek()==std::char_traits<char>::eof(),"trailing stream bytes");
    return output.str();
}
string fit(const Frames& all,const string& raw,int q) {
    std::istringstream in(raw),unused;
    std::ostringstream filters;
    post::Window window;
    for(const auto& f:all) window.show(f,unused,filters,&in,q);
    window.finish(unused,filters,&in,q);
    return filters.str();
}
struct Result { string before,after; };
Result decode(const string& stream) {
    require(stream.size()>=28,"short header");
    int q=Byte(stream[9]),mask=Byte(stream[11]);
    require((q==20 || q==24 || q==28) && mask<4,"unsupported T1 parameters");
    std::ostringstream expected;
    header(expected,q,mask);
    require(stream.compare(0,28,expected.str())==0,"header mismatch");
    std::istringstream in(stream);
    in.seekg(28);
    Frames all=blank();
    anchors(in,all,q);
    for(int i=0;i<2;++i) {
        int t=4*i;
        if(mask>>i&1) {
            const Window a{{all[t],all[t+4]},nullptr,t,q};
            put_frames(all,t,read_volume(a,in));
        } else put_frames(all,t,read_independent(in,all,t,q));
    }
    return {pixels(all),display(in,all,q)};
}

using Path=std::filesystem::path;
string load(const Path& p) {
    std::ifstream in(p,std::ios::binary|std::ios::ate);
    auto n=in.tellg();
    require(n>0 && n<=(16<<20),"unsupported input size");
    in.seekg(0);
    string s(size_t(n),'\0');
    require(bool(in.read(s.data(),n)),"short file");
    return s;
}
void save(const Path& p,const string& data) {
    require(!std::filesystem::exists(p),"output exists");
    std::ofstream out(p,std::ios::binary);
    out.write(data.data(),std::streamsize(data.size()));
    out.close();
    require(bool(out),"failed write");
}
void study(const string& raw,const string& base,const Path& dest) {
    require(raw.size()==raw_size,"wrong raw dimensions");
    std::istringstream in(base);
    auto f=Format::read(in);
    int q=f.q;
    require(f.w==W && f.h==H && f.frames==F && f.version==14 &&
            (q==20 || q==24 || q==28),"not the fixed test geometry or profile");
    Frames src=blank(),all=blank();
    std::istringstream source(raw);
    for(auto& f0:src) f0.read(source);
    anchors(in,all,q);
    const auto prefix=base.substr(16,size_t(in.tellg())-16);
    array<array<Pack,2>,2> options;
    for(int i=0;i<2;++i) {
        const int t=4*i;
        options[i][0]=independent(src,all,t,q);
        options[i][1]=volume({{all[t],all[t+4]},&src,t,q});
    }
    require(std::filesystem::create_directory(dest),"output directory exists");
    double best=std::numeric_limits<double>::infinity();
    int chosen=-1;
    for(int mask=0;mask<4;++mask) {
        std::ostringstream stream;
        header(stream,q,mask);
        stream<<prefix;
        for(int i=0;i<2;++i) {
            auto& win=options[i][mask>>i&1];
            stream<<win.bytes;
            put_frames(all,4*i,win.rec);
        }
        auto filters=fit(all,raw,q);
        std::istringstream packets(filters);
        string out=display(packets,all,q);
        stream<<filters;
        string coded=stream.str();
        auto check=decode(coded);
        require(check.before==pixels(all) && check.after==out,"standalone integrity failure");
        const auto distortion=squared(out,raw);
        const double score=distortion+rd_lambda(20*q)/256*(8.*coded.size());
        if(score<best) {best=score;chosen=mask;}
        const auto id=std::to_string(mask);
        save(dest/(id+".t1"),coded);
        save(dest/(id+".pre"),pixels(all));
        save(dest/(id+".raw"),out);
    }
    save(dest/"chosen",std::to_string(chosen)+"\n");
}
} // namespace t1

int main(int argc,char** argv) {
    using namespace t1;
    try {
        if(argc==2 && std::string_view(argv[1])=="test") {
            self_test();std::cout<<"T1 lift, clamp and occlusion checks passed.\n";
        } else if(argc==5 && std::string_view(argv[1])=="pack") {
            study(load(argv[2]),load(argv[3]),argv[4]);
        } else if(argc==5 && std::string_view(argv[1])=="decode") {
            auto result=decode(load(argv[2]));
            save(argv[3],result.after);save(argv[4],result.before);
        } else {
            std::cerr<<"t1 test | pack STIMULUS.yuv GAL14.x NEW_DIR | decode INPUT.t1 DISPLAY.yuv CODING.yuv\n";
            return 2;
        }
        return 0;
    } catch(const std::exception& e) {
        std::cerr<<"T1: "<<e.what()<<'\n';
        return 1;
    }
}
