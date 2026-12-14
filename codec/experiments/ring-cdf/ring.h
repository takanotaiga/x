// Included inside gale::exact, after Row. Experimental, not a stable profile.
// One adaptive byte law evaluated in several causal coordinate systems.
// No floating point, external dictionary, stored input or model sidecar.
struct RingCDF {
    static constexpr int predictors=8, uniform=predictors, experts=predictors+1;
    static constexpr U32 unit=1u<<24;
    using Mass = array<U32, experts>;

    // A histogram on Z/256. Fenwick prefix sums allow a translated or
    // reflected interval to be evaluated without permuting all the bins.
    struct Histogram {
        array<std::uint16_t,257> tree{};
        int count() const { return tree[256]; }
        int before(int x) const {
            int n=0;
            for (; x; x&=x-1) n+=tree[x];
            return n;
        }
        void add(int x) {
            for (int j=x+1;j<=256;j+=j&-j) ++tree[j];
            if (count()<8192) return;
            // Invert the tree, age the *bins*, then rebuild. Independent
            // rounding of cumulative nodes could violate monotonicity.
            for (int j=255;j;--j) tree[j+(j&-j)]-=tree[j];
            for (int j=1;j<=256;++j) tree[j]=(tree[j]+1)/2;
            for (int j=1;j<256;++j) tree[j+(j&-j)]+=tree[j];
        }
    };

    struct View {
        Histogram &global,&region,&local;
        int origin;
        bool flip;
        int base0,base1,base2;
        View(Histogram &g, Histogram &r, Histogram &l, int center, bool reversed)
          : global(g),region(r),local(l),
            origin((reversed ? center+1 : 256-center)&255),flip(reversed),
            base0(g.before(origin)),base1(r.before(origin)),base2(l.before(origin)) {}
        // CDF at b means P(pixel < b). In reflected coordinates the
        // interval is [center+1-b,center+1), not [center-b,center).
        U32 cdf(int b) const {
            int end=flip ? origin-b : origin+b;
            auto hits=[&](const Histogram& h,int base) {
                int v=h.before((end+256)&255);
                return flip ? base-v+(end<0?h.count():0)
                            : v-base+(end>=256?h.count():0);
            };
            // Uniform 1/16-count global prior, then shrink each finer
            // histogram to its parent with 256 pseudo-observations.
            U64 p=(U64(16*hits(global,base0)+b)*unit)/(16*global.count()+256);
            p=(U64(hits(region,base1))*unit+256*p)/(region.count()+256);
            p=(U64(hits(local,base2))*unit+256*p)/(local.count()+256);
            return U32(p);
        }
        void update(int pixel) {
            int bin=(flip ? origin+255-pixel : origin+pixel)&255;
            global.add(bin); region.add(bin); local.add(bin);
        }
    };

    // Online responsibilities, updated only after a whole byte is known.
    // The small non-zero weight floor below keeps the uniform law live.
    struct Gate {
        Mass share{32768,4096,4096,8192,4096,4096,4096,2048,2048};
        void learn(int k, U32 target, U32 period) {
            share[k]=(share[k]*(period-1)+target+period/2)/period;
        }
    };
    using Bank=array<Histogram,predictors>;
    static constexpr int regions=4*12, leaves=regions*32;
    array<Bank,4> coarse{};
    array<Bank,regions> mid{};
    array<Bank,leaves> fine{};
    array<Gate,regions> parent{};
    array<Gate,leaves*3> leaf{};

    template<class IO>
    int code(IO& io, const Row& obs, int p, int frac, int a, int spatial,
             int temporal, bool inter, bool chroma, int value) {
        int w=obs.base+obs.x[0], n=obs.base+obs.x[1], nw=obs.base+obs.x[2];
        int m=obs.base+obs.x[10], mw=obs.x[11]-obs.x[10];
        int mn=obs.x[12]-obs.x[10], mnw=obs.x[13]-obs.x[10];
        int g=2*int(chroma)+int(inter), r=g*12+a;
        int l=((r*4+spatial/2)*4+temporal/2)*2+int(std::abs(frac)>=128);
        int dx=std::abs(w-nw), dy=std::abs(n-nw);
        auto& broad=parent[r];
        auto& detail=leaf[3*l+int(dx>2*dy)+2*int(dy>2*dx)];
        auto view=[&](int k,int center,bool reverse=false) {
            return View(coarse[g][k],mid[r][k],fine[l][k],clamp(center,0,255),reverse);
        };
        View v[]={view(0,p,frac<0),view(1,w),view(2,n),view(3,obs.base),
                  view(4,clamp(obs.base,min(w,n),max(w,n))),view(5,0),
                  view(6,m),view(7,m+clamp(mw+mn-mnw,min(mw,mn),max(mw,mn)))};
        int active=inter?predictors:predictors-2;
        Mass weights{},lo{},hi{};
        hi.fill(unit);
        U64 scale=0;
        for (int k=0;k<experts;++k) {
            if (k>=active && k!=uniform) continue;
            weights[k]=8+broad.share[k]+3*detail.share[k];
            scale+=weights[k];
        }

        // CDF (Q24) times weights (<2^19 each); even the maximum
        // weighted sum times 4096 fits U64. No zero-width uniform bin.
        U64 low=0, high=scale*unit;
        int pixel=0;
        for (int step=128;step;step>>=1) {
            int b=pixel+step;
            Mass cuts{};
            cuts[uniform]=U32(b)*(unit/256);
            U64 pivot=U64(cuts[uniform])*weights[uniform];
            for (int k=0;k<active;++k) {
                cuts[k]=v[k].cdf(b);
                pivot+=U64(cuts[k])*weights[k];
            }
            U64 d=high-low;
            U32 left=U32(((pivot-low)*4096+d/2)/d);
            if (io.fixed(clamp(left,1u,4095u),value>=b)) {
                lo=cuts; low=pivot; pixel=b;
            } else {
                hi=cuts; high=pivot;
            }
        }
        for (int k=0;k<experts;++k) if (weights[k]) {
            U64 contribution=U64(hi[k]-lo[k])*weights[k];
            U32 posterior=U32((contribution*65536+(high-low)/2)/(high-low));
            broad.learn(k,posterior,64);
            detail.learn(k,posterior,16);
            if (k!=uniform) v[k].update(pixel);
        }
        return pixel;
    }
};
