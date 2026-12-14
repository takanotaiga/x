// Inside gale::multiscale. Estimate slopes entirely from already
// reconstructed 8x4 top and 4x8 left strips.
namespace rays {
struct Edge {
    array<int,8> line{};
    int slope=0;
    Edge(const Plane& plane,int x,int y,bool top) {
        auto v=[&](int k,int j) {
            return int(top?plane.row(y+j)[x+k]:plane.row(y+k)[x+j]);
        };
        int gh=0,gg=4096;
        for(int j=-4;j<-1;++j) for(int k=0;k<7;++k) {
            int a=v(k,j),b=v(k+1,j),c=v(k,j+1),d=v(k+1,j+1);
            int g=b-a+d-c,h=c-a+d-b;
            gh+=g*h;gg+=g*g;
        }
        slope=clamp(signed_div(32*gh,gg),-64,64);
        for(int k=0;k<8;++k) line[k]=v(k,-1);
    }
    int sample(int index,int distance) const {
        int phase=clamp(32*index+distance*slope,0,7*32);
        int i=phase/32,a=phase%32;
        return ((32-a)*line[i]+a*line[min(i+1,7)]+16)/32;
    }
};

struct Mark {
    size_t cursor=0;
    U32 range=1;
    double price=0;
    Mark()=default;
    explicit Mark(Replay& r):cursor(r.input.cursor),range(r.input.range),price(r.price) {}
    template<class IO> explicit Mark(IO&) {}
    double since(const Mark& other) const {
        require(cursor>=other.cursor,"backward price");
        double bits=8.*(cursor-other.cursor)+std::log2(double(other.range)/range);
        require(bits>=0 && std::abs(bits-(price-other.price))<1e-5,"range price mismatch");
        return bits;
    }
};
struct Trial {
    array<Byte,64> rec{};
    double bits=0;
    int count=0,sse=0;
    U32 range=0;
};

// Keep the full adaptive prefix but journal only the weight updates.
// The temporary GAL11 packet is a syntax carrier between the regular
// quantizer and the unmodified packed-model replay, not a transmitted
// packet. Its local framing is not part of the packed rate.
inline Trial evaluate(Replay& io,const Plane& dst,const Plane& src,int x,int y,
                      const Block& p,int mode,int q,int near) {
    auto& model=io.model;
    require(!model.changes,"nested shadow");
    auto table=std::move(model.w);
    BoundaryModel save=model;
    model.w=std::move(table);
    BoundaryModel::Changes journal;
    model.changes=&journal;
    Models encoding=model.initial,decoding=model.initial;
    Writer base(encoding);
    Coeff c;
    forward(src,x,y,p.data(),c);
    int count=frequency(base,c,1000,q,near,40000);
    std::stringstream stream;
    base.finish(stream);
    Reader input(decoding,stream,2048);
    Models scratch,verification=save.initial;
    Writer shadow(scratch),check(verification);
    shadow.range=io.input.range;
    Replay replay{input,model,false,&shadow,&check};
    model.projection(p.data(),8,16,mode,4);
    model.prepare(dst,x,y,p.data(),8,16,basis);
    Coeff out{};
    Trial t;
    t.count=frequency(replay,out,1000,q,near,40000);
    input.finish();
    for(int i=0;i<5;++i) check.flush_byte();
    require(t.count==count && c==out && check.data==base.data,"unmatched syntax");
    t.range=shadow.range;
    t.bits=8.*(shadow.data.size()+shadow.run-1)+std::log2(double(io.input.range)/shadow.range);
    require(t.bits>=0,"negative residual cost");
    Plane rec(8,8);
    reconstruct(rec,0,0,p.data(),out,count>int(out[0]!=0));
    for(int j=0;j<8;++j) for(int i=0;i<8;++i) {
        t.rec[8*j+i]=rec.row(j)[i];
        int e=int(t.rec[8*j+i])-src.row(y+j)[x+i];
        t.sse+=e*e;
    }
    for(auto it=journal.rbegin();it!=journal.rend();++it) model.w[it->first]=it->second;
    save.w=std::move(model.w);
    model=std::move(save);
    return t;
}

struct Stats {
    int eligible=0,chosen=0,top=0,left=0,blend=0,hybrid=0;
    U64 old_error=0,new_error=0;
    double direction=0,residual=0,reduction=0;
};

struct Meter {
    std::ifstream original;
    std::unique_ptr<Picture> frame;
    int current=-1;
    Stats stats[9][2]{};
    Trial base{},best{};
    int picked=-1;
    Mark start;
    Stats* active=nullptr;

    void open(const char* path) {
        original.open(path,std::ios::binary|std::ios::ate);
        require(original && original.tellg()==std::streamoff(352*288*3/2*9),"expected nine CIF pictures");
        frame=std::make_unique<Picture>(352,288);
    }
    void select(int t) {
        if(!frame) return;
        require(!active && t>=0 && t<9,"bad picture");
        current=t;
        original.seekg(std::streamoff(t*352*288*3/2));
        frame->read(original);
    }
    void begin(Replay& io,const Mark& header,const Plane& dst,int x,int y,const Block& p,
               int mode,int q,int near,bool split) {
        if(!frame || mode>=5 || x<4 || y<4) return;
        require(!active && current>=0 && io.packed && x+8<=dst.w && y+8<=dst.h,"bad child");
        active=&stats[current][split];
        start=Mark(io);
        active->direction+=start.since(header);
        const Plane& src=frame->p[0];
        base=evaluate(io,dst,src,x,y,p,mode,q,near);
        best=base;picked=-1;
        Edge top(dst,x,y,true),left(dst,x,y,false);
        array<Block,4> alternatives{};
        for(int j=0;j<8;++j) for(int i=0;i<8;++i) {
            int a=top.sample(i,j+1),b=left.sample(j,i+1),k=16*j+i;
            int blend=((i+1)*a+(j+1)*b+(i+j+2)/2)/(i+j+2);
            alternatives[0][k]=Byte(a);alternatives[1][k]=Byte(b);
            alternatives[2][k]=Byte(blend);alternatives[3][k]=Byte((p[k]+blend+1)/2);
        }
        for(int k=0;k<4;++k) {
            auto t=evaluate(io,dst,src,x,y,alternatives[k],mode,q,near);
            if(t.sse<=base.sse && t.bits+2<base.bits && t.bits<best.bits) {
                best=t;picked=k;
            }
        }
    }
    void finish(Replay& io,const Plane& dst,int x,int y,int count) {
        if(!active) return;
        double price=Mark(io).since(start);
        require(count==base.count && std::abs(price-base.bits)<1e-6 && io.input.range==base.range,
                "baseline price mismatch");
        for(int j=0;j<8;++j)
            require(!std::memcmp(base.rec.data()+8*j,dst.row(y+j)+x,8),"baseline pixels mismatch");
        auto& s=*active;
        ++s.eligible;
        s.residual+=price;
        s.old_error+=base.sse;
        s.new_error+=best.sse;
        if(picked>=0) {
            ++s.chosen;
            s.top+=picked==0;s.left+=picked==1;s.blend+=picked==2;s.hybrid+=picked==3;
            s.reduction+=price-best.bits;
        }
        active=nullptr;
    }
    void report() const {
        require(!active,"incomplete child");
        std::cout.precision(17);
        for(auto& pair:stats) for(auto& s:pair)
            std::cout<<s.eligible<<' '<<s.chosen<<' '<<s.top<<' '<<s.left<<' '
                     <<s.blend<<' '<<s.hybrid<<' '<<s.old_error<<' '<<s.new_error<<' '
                     <<s.direction<<' '<<s.residual<<' '<<s.reduction<<'\n';
    }
};
inline Meter meter;
} // namespace rays
