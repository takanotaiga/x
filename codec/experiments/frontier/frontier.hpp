// Included inside namespace gale after emit_frequency in the experiment.
namespace frontier {
inline bool enabled=false;

// Only the 800 contexts for this subband can change during emission.
// Arithmetic byte normalization is independent of the coder's low word:
// each shift emits or defers exactly one byte, even across carry chains.
struct Price {
    int base;
    std::uint16_t prob[800];
    U32 range;
    unsigned shifts=0;
    Price(const Writer& io,int start):base(start),range(io.range) {
        std::copy_n(io.model.zero.data()+base,800,prob);
    }
    bool bit(int context,bool value) {
        const int index=context-base;
        require(unsigned(index)<800,"frontier context overflow");
        const int p=prob[index];
        const U32 left=(range>>12)*p;
        range=value?range-left:left;
        while(range<(1u<<24)) {range<<=8; ++shifts;}
        prob[index]=value?p-((p+15)>>5):p+((4096-p+15)>>5);
        return value;
    }
    double bits(const Writer& io) const {return shifts*8.+std::log2(double(io.range)/range);}
};
inline double score(const Writer& io,const Coeff& original,Coeff levels,int last,
                    int base,int near,int q,int limit) {
    Price p(io,base);
    emit_frequency(p,levels,base,q,near,limit,last);
    double loss=0;
    for(int k=0;k<64;++k) {
        const double e=original[k]-levels[k];
        loss+=e*e;
    }
    return loss+rd_lambda(q)*p.bits(io);
}

struct Node {
    double loss;
    int back,level;
};
struct End {double loss=std::numeric_limits<double>::infinity(); int id=-1;};
struct Costs {
    int size;
    double value[3];
    int level[3];
};
// Use the encoder's original motion shortlist. At actual residual writes
// retain all reachable (position, capped AC count, activity) states, and
// compare the four best distinct terminal states to the current encoder's
// answer and the empty block under evolving probabilities.
inline int choose(const Writer& io,Coeff& c,int base,int near,int q,int limit) {
    const auto input=c;
    const int dcstep=max(12,(q*7+4)/8);
    int winner=quantize_rd(io.model,c,base,near,q,dcstep);
    int events[64],n=0;
    for(int t=1;t<=63;++t)
        if(3*std::abs(input[scan[t]])>=q) events[n++]=t;
    if(!n) return winner;
    const double lambda=rd_lambda(q);
    const Rate r{io.model};
    auto cost=[&](int key,bool v){return lambda*r.value(base+key,v);};
    auto prepare=[&](Costs& list,int v,int step,int ctx,int signctx) {
        const int center=(std::abs(v)+step/2)/step;
        list.size=0;
        for(int mag=max(1,center-1);mag<=center+1 && mag*step<=limit;++mag) {
            Rate price{io.model};
            magnitude(price,base+ctx,mag);
            const double a=mag*step;
            const int k=list.size++;
            list.value[k]=a*(a-2*std::abs(v))+lambda*price.bits+cost(signctx,v<0);
            list.level[k]=v<0?-mag:mag;
        }
    };
    // IDs 0/1 are the two possible DC starts. Each AC position has
    // 16 slots: 8 activities after one AC, then 8 after two or more.
    Node path[2+64*16];
    unsigned live[64]{};
    array<End,4> terminal{};
    auto finish=[&](double loss,int id) {
        End e{loss,id};
        for(auto& current:terminal) if(e.loss<current.loss) std::swap(current,e);
    };
    const double coded=cost(near,true);
    path[0]={coded+cost(12+near,false),-1,0};
    path[1]={std::numeric_limits<double>::infinity(),-1,0};
    if(std::abs(input[0])*3>=dcstep) {
        Costs dc;
        prepare(dc,input[0],dcstep,24,35);
        for(int k=0;k<dc.size;++k) {
            double v=coded+cost(12+near,true)+dc.value[k];
            if(v<path[1].loss) path[1]={v,-1,dc.level[k]};
        }
    }
    Costs prices[64][4];
    unsigned valid[64]{};
    // Ascending starts mean the magnitude context's group can only grow.
    // Per event and activity slot, a cache entry is never read after
    // being overwritten by a different group that could still be needed.
    auto expand=[&](int id,int pos,int count,int activity,int next) {
        int start=pos+1;
        const Node from=path[id];
        if(start>63) {finish(from.loss,id);return;}
        const int group=int(std::bit_width(unsigned(start)))-1;
        const int stop=40+group*6+count*2+(near>2);
        if(id) finish(from.loss+cost(stop,false),id);
        double prefix=from.loss+(id?cost(stop,true):0);
        const int slot=min(activity,3),key=4*group+slot;
        auto sig=[&](int t) {
            const int band=int(std::bit_width(unsigned(t)))-1;
            return 100+48*band+12*min(t-start,3)+count*4+min(near/2,3);
        };
        int skipped=start;
        for(int j=next;j<n;++j) {
            int t=events[j];
            while(skipped<t) prefix+=cost(sig(skipped++),false);
            const double prior=prefix+(t<63?cost(sig(t),true):0.);
            auto& list=prices[t][slot];
            if(!(valid[t]&(1u<<key))) {
                prepare(list,input[scan[t]],q,400+12*key,700);
                valid[t]|=1u<<key;
            }
            for(int v=0;v<list.size;++v) {
                const int level=list.level[v];
                const int state=(count?8:0)+((activity+min(std::abs(level),8))>>1);
                const double loss=prior+list.value[v];
                auto& to=path[2+16*t+state];
                if(!(live[t]&(1u<<state)) || loss<to.loss) {
                    to={loss,id,level};
                    live[t]|=1u<<state;
                }
            }
        }
    };
    expand(0,0,0,0,0);
    if(path[1].level) expand(1,0,0,0,0);
    for(int j=0;j<n;++j) {
        const int t=events[j];
        for(auto set=live[t];set;set&=set-1) {
            const int s=std::countr_zero(set);
            expand(2+16*t+s,t,1+(s>=8),s%8,j+1);
        }
    }
    // Price in coefficient units, not idealized or eventual file bytes.
    // The incumbent wins ties; no path can make this local estimate worse.
    double best=std::numeric_limits<double>::infinity();
    auto consider=[&](const Coeff& trial,int last) {
        if(c==trial) return;
        if(!std::isfinite(best)) best=score(io,input,c,winner,base,near,q,limit);
        const double z=score(io,input,trial,last,base,near,q,limit);
        if(z<best) {c=trial;winner=last;best=z;}
    };
    if(winner>=0) consider(Coeff{},-1);
    for(auto e:terminal) {
        if(e.id<0) break;
        Coeff trial{};
        int id=e.id;
        for(;id>=2;id=path[id].back) trial[scan[(id-2)/16]]=path[id].level;
        trial[0]=path[id].level;
        consider(trial,e.id>=2?(e.id-2)/16:0);
    }
    return winner;
}
} // namespace frontier
