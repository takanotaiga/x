// Included inside namespace gale after EntropyPass. Separate state at
// the two spatial scales. No full-resolution originals at decode time.
class Shelf {
    Models contexts;
    std::unique_ptr<Picture> previous;
    std::unique_ptr<EntropyPass> repacker;

    static Picture reduce(const Picture& src) {
        Picture small(src.p[0].w/2,src.p[0].h/2);
        for(int p=0;p<3;++p) {
            auto& out=small.p[p];
            const auto& s=src.p[p];
            for(int y=0;y<out.h;++y) {
                for(int x=0;x<out.w;++x) {
                    const auto *a=s.row(2*y)+2*x, *b=s.row(2*y+1)+2*x;
                    out.row(y)[x]=Byte((a[0]+a[1]+b[0]+b[1]+2)>>2);
                }
                std::fill(out.row(y)+out.w,out.row(y)+out.stride,out.row(y)[out.w-1]);
            }
            for(int y=out.h;y<((out.h+15)&~15);++y)
                std::memcpy(out.row(y),out.row(out.h-1),out.stride);
        }
        return small;
    }

    static Picture expand(const Picture& low) {
        Picture result(low.p[0].w*2,low.p[0].h*2);
        // Quarter phases 3/4 for even outputs, 1/4 for odd.
        // Clamp the support, not each product. One final Q14 rounding.
        constexpr int tap[2][4]={{-3,29,111,-9},{-9,111,29,-3}};
        for(int p=0;p<3;++p) {
            const auto& s=low.p[p];
            auto& dst=result.p[p];
            for(int y=0;y<dst.h;++y) for(int x=0;x<dst.w;++x) {
                int sum=8192;
                const int i=(x+1)/2-2,j=(y+1)/2-2;
                for(int v=0;v<4;++v) for(int u=0;u<4;++u)
                    sum+=tap[x&1][u]*tap[y&1][v]*s.sample(i+u,j+v);
                dst.row(y)[x]=Byte(clamp(sum>>14,0,255));
            }
        }
        return result;
    }

public:
    template<bool encode>
    Picture canvas(int w,int h,int q,int distance,const Picture* source,
                   std::istream& in,std::ostream& out,bool packed,bool rewrite,bool train) {
        const int step=max(12,6*q);
        auto low=std::make_unique<Picture>(w/2,h/2);
        if constexpr(encode) {
            auto input=reduce(*source);
            Writer writer(contexts);
            picture_code(writer,*low,&input,previous.get(),nullptr,distance,1,step,11);
            writer.finish(out);
        } else {
            Reader packet(contexts,in,U64(w)*h*3+32768);
            if(packed || rewrite) {
                if(!repacker) repacker=std::make_unique<EntropyPass>();
                repacker->picture(packet,*low,previous.get(),nullptr,distance,1,step,6,
                                  packed,rewrite?&out:nullptr);
            } else {
                picture_code(packet,*low,nullptr,previous.get(),nullptr,distance,1,step,11);
                packet.finish();
                if(train) packet.copy_packet(out);
            }
        }
        previous=std::move(low);
        return expand(*previous);
    }
};
