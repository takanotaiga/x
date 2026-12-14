// Inside gale::exact. Integer-only, causal and independent of the source.
// Votes are ternary: candidate absent (0), predicts bit 0 (1), bit 1 (2).
// Model both sides of the residual split, including suffixes and signs.
struct Fork {
    int p, base, top, scale, side, phase;
    array<int,14> hints;
    int lo = 0, hi;
    bool signing = false, flip;
    int split = 0, type = 0;
    std::vector<int>& memory;

    Fork(std::vector<int>& state, const Row& obs, int prediction, int frac,
         bool inter, bool chroma, int local_scale, int x, int r,
         const array<int,4>& recent)
         : p(prediction), base(min(p,255-p)), top(255-base),
           scale(local_scale), side(chroma), phase((x&1)+2*(r&1)),
           hi(top), flip(frac<0), memory(state) {
        auto get=[&](int i){return obs.base+obs.x[i];};
        int w=get(0),n=get(1),nw=get(2),ne=get(3);
        int med=median(w,n,obs.base);
        int mc=inter?get(10):-1;
        // A negative number is an unavailable byte, not a residual.
        hints={w,n,nw,ne,med,clamp(obs.base,0,255),mc,
               inter?clamp(median(get(11),get(12),get(11)+get(12)-get(13)),0,255):-1,
               clamp(2*w-get(4),0,255),clamp(2*n-get(5),0,255),
               recent[0],recent[1],recent[2],recent[3]};
    }

    // Turn the original model probability into a logit for additive
    // calibration. Clamp the odds to the same limits as Blend.
    static int logit(int p0) {
        static const auto inverse=[] {
            array<int,4097> table{};
            int z=0;
            for (int i=2048;i>0;--i) {
                while(z<512 && Blend::probability(16*z)>i) ++z;
                table[i]=z*16;
                table[4096-i]=-z*16;
            }
            return table;
        }();
        return inverse[clamp(p0,1,4095)];
    }

    // Sign bit = (delta < 0) xor flip. Magnitude forks bisect [lo,hi]
    // into [lo,split-1] and [split,hi]. Sign is only coded at lo=hi>0.
    int vote(int v) const {
        if (v<0 || v>255) return 0;
        int mag=std::abs(v-p);
        if (mag<lo || mag>hi) return 0;
        return 1+(signing?((v<p)!=flip):mag>=split);
    }

    template<class IO> bool bit(IO& io,int p0,bool value) {
        auto code=[&]() -> bool {
            if (signing) {
                require(lo==hi && lo>0,"premature sign");
                if (lo>p) return flip;
                if (lo>255-p) return !flip;
            } else {
                if (split<=lo) return true;
                if (split>hi) return false;
            }
            array<int,14> v{};
            for (int i=0;i<14;++i) v[i]=vote(hints[i]);
            const int t=signing?lo:split;
            int lg=log2p(t)-1;                          // 0..7
            int fraction=((t<<2)>>lg)-4;              // 0..3
            int size=4*lg+fraction;                    // 0..31
            int range=clamp((base*8)/(t+1),0,15);    // relative headroom
            int z=logit(p0);
            int conf=clamp((z+128)/256,-10,10)+10;
            int edge=vote(0)*3+vote(255);
            int studio=vote(16)*3+vote(side?240:235);
            int dir=signing && ((p<128)!=flip);       // polarity of nearer boundary
            int near=clamp(size-scale,-12,12)+12;
            int level=min(7,scale/4);
            int wn=v[0]*3+v[1];
            int motion=v[6]*3+v[7];
            int pair=v[2]*3+v[3];
            int mip=v[4]*3+v[5];
            int hist=((v[10]*3+v[11])*3+v[12])*3+v[13];
            // Partition the table by fork type, never share an address
            // between two different terms active in the same decision.
            int* w=memory.data()+type*16384;
            array<int,21> bins{
                conf,                                        // 0..20
                32+conf*32+size,                             // ..703
                704+(side*32+size)*32+scale,                 // ..2751
                2752+(conf*2+side)*25+near,                  // ..3801
                3840+(range*32+size)*2+dir,                  // ..4863
                4864+(conf*16+range)*2+dir,                  // ..5535
                5536+(edge*9+studio)*8+lg,                   // ..6183
                6192+(wn*9+pair)*8+level,                    // ..6839
                6840+(wn*9+motion)*8+level,                  // ..7487
                7488+(motion*9+mip)*8+lg,                    // ..8135
                8144+(wn*9+mip)*8+lg,                        // ..8791
                8800+((v[8]*3+v[9])*9+wn)*8+lg,             // ..9447
                9448+hist*8+lg,                              // ..10095
                10096+(hist*9+wn),                           // ..10824
                10832+(wn*9+motion)*21+conf,                 // ..12532
                12544+(mip*9+pair)*21+conf,                  // ..14244
                14256+(phase*8+level)*8+lg,                  // ..14511
                14512+(edge*9+studio)*2+dir,                 // ..14673
                14680+((p>>5)*8+lg)*8+level,                 // ..15191
                15200+(v[6]*8+lg)*25+near,                   // ..15799
                15800+(wn*8+lg)*8+level                      // ..16375
            };
            int delta=0;
            for(int k:bins) delta+=w[k];
            int calibrated=delta ? Blend::probability(z+delta/1536) : p0;
            bool b=io.fixed(calibrated,value);
            int e=calibrated-(b?0:4096);
            for(int k:bins) w[k]=clamp(w[k]+e,-4194304,4194304);
            return b;
        };
        const bool bit=code();
        if constexpr (IO::encoding)
            require(bit==value,"encoder symbol outside fork");
        if (!signing) {
            if (bit) lo=max(lo,split);
            else hi=min(hi,split-1);
            require(lo<=hi,"empty fork");
        }
        return bit;
    }

    template<class IO> struct Gate {
        Fork& fork;
        IO& io;
        bool fixed(int prob,bool value) { return fork.bit(io,prob,value); }
    };

    template<class IO> bool tail(IO& io,int context,int threshold,bool value,bool suffix) {
        type=suffix?3:2;
        split=threshold;
        bool bit_value=bit(io,io.model.zero[context],value);
        io.model.update(context,bit_value);
        return bit_value;
    }
};
