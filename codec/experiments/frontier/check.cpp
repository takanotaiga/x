#define main xcodec_cli
#include "xcodec.cpp"
#undef main
#include <random>
#include <iostream>

int main() {
    using namespace gale;
    std::mt19937 random(234857);
    Models live;
    Writer writer(live);
    unsigned changed=0;
    for(int trial=0;trial<1536;++trial) {
        const int base=trial%3==0?200:trial%3==1?11800:20600;
        const int limit=trial%3==0?40000:trial%3==1?71000:135000;
        const int q=12+random()%5520,near=random()%8;
        const int step=max(12,(q*7+4)/8);
        for(int k=0;k<800;++k) live.zero[base+k]=16+random()%4065;
        Coeff original{};
        const unsigned n=random()%65;
        for(unsigned i=0;i<n;++i) {
            int t=random()%64;
            int radius=min(limit/2,5*q);
            original[scan[t]]=int(random()%(2*radius+1))-radius;
        }
        if(trial%5==0) original[scan[63]]=q;
        auto stock=original,rich=original;
        const int a=quantize_rd(live,stock,base,near,q,step);
        const int b=frontier::choose(writer,rich,base,near,q,limit);
        require(frontier::score(writer,original,rich,b,base,near,q,limit)<=
                frontier::score(writer,original,stock,a,base,near,q,limit),"local regression");
        changed+=stock!=rich;
        int last=-1;
        for(int t=0;t<64;++t) if(rich[scan[t]]!=0) last=t;
        require(last==b,"noncanonical end");
        frontier::Price estimate(writer,base);
        auto predicted=rich;
        int count=emit_frequency(estimate,predicted,base,q,near,limit,b);
        const auto bytes=writer.data.size()+writer.run;
        require(count==emit_frequency(writer,rich,base,q,near,limit,b),"count mismatch");
        require(estimate.range==writer.range && predicted==rich,"range or coefficient mismatch");
        require(estimate.shifts==writer.data.size()+writer.run-bytes,"carry mismatch");
        require(std::equal(estimate.prob,estimate.prob+800,live.zero.begin()+base),"probability mismatch");
    }
    require(changed>0,"no alternate path");
    std::cout<<"1536 price/reconstruction/local-regression checks, "<<changed<<" changes\n";
}
