// Included within namespace gale. Inputs to the pyramid are Q4 residuals.
namespace splice {
template<int N> using Tile=array<int,N*N>;

// Subtracting symmetric first differences of the midpoints predicts
// the odd-even detail of an interior ramp. Two smaller companion shears
// reduce the resulting low/high correlation. Each update has an exact
// integer inverse because its source half is untouched by the update.
template<bool inverse>
void split(int* p,int n,int stride) {
    int low[16],high[16];
    const int h=n/2;
    if constexpr(!inverse) {
        for(int i=0;i<h;++i) {
            int even=p[2*i*stride],odd=p[(2*i+1)*stride];
            high[i]=odd-even;
            low[i]=even+((high[i]+1)>>1);
        }
    } else {
        for(int i=0;i<h;++i) {
            low[i]=p[i*stride];
            high[i]=p[(h+i)*stride];
        }
    }
    constexpr int sign=inverse?1:-1;
    auto companion=[&] {
        for(int i=0;i<h;++i) {
            int a=i?high[i-1]:-high[0],b=i+1<h?high[i+1]:-high[h-1];
            low[i]+=sign*((b-a+16)>>5);
        }
    };
    companion();
    for(int i=0;i<h;++i) {
        int a=low[max(0,i-1)],b=low[min(h-1,i+1)];
        high[i]+=sign*((b-a+2)>>2);
    }
    companion();
    for(int i=0;i<h;++i) {
        if constexpr(inverse) {
            int even=low[i]-((high[i]+1)>>1);
            p[2*i*stride]=even;
            p[(2*i+1)*stride]=even+high[i];
        } else {
            p[i*stride]=low[i];p[(h+i)*stride]=high[i];
        }
    }
}

template<int N,bool inverse> void pyramid(Tile<N>& v) {
    static_assert(N==16 || N==32);
    for(int n=inverse?16:N;n>=16 && n<=N;n=inverse?n*2:n/2) {
        for(int pass=0;pass<2;++pass) {
            bool vertical=bool(pass)!=inverse;
            for(int i=0;i<n;++i) split<inverse>(v.data()+(vertical?i:i*N),n,vertical?N:1);
        }
    }
}

// A low half has nominal gain sqrt(2), a high half 1/sqrt(2).
// The two axes together need only integral powers of two.
template<int N> int exponent(int x,int y) {
    if constexpr(N==32)
        if(x<16 && y<16) return 2-(x>=8)-(y>=8);
    return 1-(x>=N/2)-(y>=N/2);
}

template<bool inverse> void cosine(Coeff& a,int e) {
    Coeff b;
    auto pass8=[](const Coeff& src,Coeff& dst,int shift) {
        for(int y=0;y<8;++y) for(int x=0;x<8;++x) {
            std::int64_t acc=1<<(shift-1);
            for(int i=0;i<8;++i)
                acc+=std::int64_t(src[8*y+i])*(inverse?basis[i][x]:basis[x][i]);
            dst[8*x+y]=int(acc>>shift);
        }
    };
    pass8(a,b,inverse?12+e:12);pass8(b,a,inverse?12:12-e);
}

template<int N,class IO> int code(IO& io,Plane& dst,const Plane* src,int x,int y,
                                  const Byte* pred,bool spatial,int q,int& near) {
    Tile<N> v{};
    if constexpr(IO::encoding) {
        for(int j=0;j<N;++j) for(int i=0;i<N;++i)
            v[j*N+i]=16*(int(src->row(y+j)[x+i])-pred[j*N+i]);
        pyramid<N,false>(v);
    }
    if constexpr(std::is_same_v<IO,Replay>) {
        // Whole-DCT border projection is invalid for this representation.
        // Initialize the grid but disable those edge cues for lifted tiles.
        io.model.mask=0;
    }
    int total=0;
    constexpr int order[16]{0,1,4,8,5,2,3,6,9,12,13,10,7,11,14,15};
    for(int k=0;k<N*N/64;++k) {
        int u=N==16?k:order[k];
        int col=u%(N/8),row=u/(N/8),offset=col*8+row*8*N;
        const int e=exponent<N>(col*8,row*8);
        Coeff c{};
        if constexpr(IO::encoding) {
            for(int j=0;j<8;++j) for(int i=0;i<8;++i) c[8*j+i]=v[offset+j*N+i];
            cosine<false>(c,e);
        }
        if constexpr(std::is_same_v<IO,Replay>) {
            io.model.tilex=8*col;io.model.tiley=8*row;
        }
        const int base=N==16?6200+800*(k+4*int(spatial)):
                             15000+800*(min(3,col+row)+4*int(spatial));
        int count=frequency(io,c,base,q,near,300000);
        near=(near+min(7,int(std::bit_width(unsigned(count))))+1)/2;
        total+=count;
        cosine<true>(c,e);
        for(int j=0;j<8;++j) for(int i=0;i<8;++i) v[offset+j*N+i]=c[8*j+i];
    }
    pyramid<N,true>(v);
    for(int j=0;j<N;++j) for(int i=0;i<N;++i)
        dst.row(y+j)[x+i]=Byte(clamp(pred[N*j+i]+((v[N*j+i]+8)>>4),0,255));
    return total;
}

struct Count {U64 flags=0,lifted=0;double bits=0;};
inline array<Count,2> counters{};

template<int N,class IO,class Base>
int choose(IO& io,Plane& dst,const Plane* src,int x,int y,
           const Byte* pred,bool spatial,int q,int& near,Base base) {
    const int ctx=31000+4*int(N==32)+2*int(spatial)+int(near>1);
    auto emit=[&](auto& writer,int& state,bool lift) {
        if(writer.bit(ctx,lift)) return code<N>(writer,dst,src,x,y,pred,spatial,q,state);
        return base(writer,state);
    };
    if constexpr(IO::encoding) {
        auto trial=[&](bool lift) {
            int state=near;
            Models models=io.model;
            Writer writer(models);
            writer.range=io.range;writer.low=io.low;writer.run=io.run;writer.pending=io.pending;
            emit(writer,state,lift);
            auto bytes=std::int64_t(writer.data.size()+writer.run)-std::int64_t(io.run);
            double bits=8.*bytes+std::log2(double(io.range)/writer.range);
            int error=0;
            for(int j=y;j<min(dst.h,y+N);++j) for(int i=x;i<min(dst.w,x+N);++i) {
                int d=int(dst.row(j)[i])-src->row(j)[i];
                error+=d*d;
            }
            return error+rd_lambda(q)*bits/256;
        };
        double plain=trial(false);
        return emit(io,near,trial(true)<plain);
    } else if constexpr(std::is_same_v<IO,Replay>) {
        const auto cursor=io.input.cursor;
        const auto range=io.input.range;
        bool lift=io.bit(ctx,false);
        if(io.packed && !io.output) {
            auto& c=counters[N==32];
            ++c.flags;c.lifted+=lift;
            c.bits+=8.*(io.input.cursor-cursor)+std::log2(double(range)/io.input.range);
        }
        if(lift) return code<N>(io,dst,src,x,y,pred,spatial,q,near);
        return base(io,near);
    } else return emit(io,near,false);
}
} // namespace splice
