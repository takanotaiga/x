// Inserted in temporary instrumented source, inside namespace xqp.
// L,D are from the existing exact sparse LDL symbolic/numeric routines.
// No diagonal modification or numerical dropping is used.
struct Metric {
    using Bits=std::array<std::uint64_t,10>;
    using R=probe::Real;
    struct Term {int i,j; R value;};
    detail::Profile::Compact factor;
    Ids perm;
    Vec scale,aux;
    R size_bound=1.;
    bool live=false;
    probe::Visit& rec;
    explicit Metric(probe::Visit& v):rec(v){}
    bool reject(const char* why) {rec.route=why;return false;}
    bool build(const Csr& p,const Csr& a,const Ids& active_rows,
               const Vec& left,const Vec& right,size_t budget) {
        int n=p.rows(),words=(n+63)/64;
        if (n<1 || n>640 || active_rows.empty()) return reject("shape");
        for (int i:active_rows) {
            int w=a.ptr[i+1]-a.ptr[i];
            rec.terms+=w*(w+1)/2;
            ++probe::index;
            if (rec.terms>24*n) return reject("terms");
        }
        std::vector<Bits> adjacency(n,Bits{});
        std::vector<Term> terms;
        terms.reserve(p.val.size()+n+rec.terms);
        auto add=[&](int i,int j,R value) {
            ++probe::index;
            terms.push_back({i,j,value});
            if (i!=j) {
                adjacency[i][j/64]|=std::uint64_t(1)<<(j%64);
                adjacency[j][i/64]|=std::uint64_t(1)<<(i%64);
                probe::index+=2;
            }
        };
        for (int i=0;i<n;++i) {
            add(i,i,0.);
            for (int k=p.ptr[i];k<p.ptr[i+1];++k)
                add(i,p.col[k],left[i]*p.val[k]*left[p.col[k]]);
        }
        for (size_t k=0;k<active_rows.size();++k) {
            int i=active_rows[k];
            for (int t=a.ptr[i];t<a.ptr[i+1];++t) {
                R c=right[k]*a.val[t]*left[a.col[t]];
                for (int j=a.ptr[i];j<=t;++j)
                    add(a.col[t],a.col[j],c*(right[k]*a.val[j]*left[a.col[j]]));
            }
        }
        auto degree=[&](int i) {
            int d=0;
            for (int w=0;w<words;++w) d+=std::popcount(adjacency[i][w]);
            probe::index+=words;
            return d;
        };
        Ids deg(n);
        perm.resize(n);
        for (int i=0;i<n;++i) deg[i]=degree(i);
        size_t room=std::min(size_t(16*n),budget);
        // Exact elimination, first index among equal degrees.
        for (int j=0;j<n;++j) {
            int k=int(std::min_element(deg.begin(),deg.end())-deg.begin());
            probe::index+=n;
            int d=deg[k];
            rec.peak=std::max(rec.peak,d);
            rec.square+=d*d;
            rec.slots+=1+d;
            if (d>64 || rec.square>256*n || size_t(rec.slots)>room)
                return reject("fill");
            perm[k]=j;
            deg[k]=n+1;
            probe::index+=words;
            for (int w=0;w<words;++w) {
                auto b=adjacency[k][w];
                while (b) {
                    int i=64*w+std::countr_zero(b);
                    b&=b-1;
                    for (int q=0;q<words;++q) adjacency[i][q]|=adjacency[k][q];
                    adjacency[i][i/64]&=~(std::uint64_t(1)<<(i%64));
                    adjacency[i][k/64]&=~(std::uint64_t(1)<<(k%64));
                    probe::index+=words+3;
                    deg[i]=degree(i);
                }
            }
        }
        for (auto& t:terms) {
            t.i=perm[t.i]; t.j=perm[t.j];
            if (t.i<t.j) std::swap(t.i,t.j);
        }
        probe::index+=terms.size();
        std::sort(terms.begin(),terms.end(),[](const Term& u,const Term& v) {
            ++probe::index;
            return u.i<v.i || (u.i==v.i && u.j<v.j);
        });
        Csr h,empty;
        Vec sums(n);
        size_t cur=0;
        for (int i=0;i<n;++i) {
            while (cur<terms.size() && terms[cur].i==i) {
                int j=terms[cur].j;
                R c=0.;
                do {c+=terms[cur++].value;}
                while (cur<terms.size() && terms[cur].i==i && terms[cur].j==j);
                if (!probe::isfinite(c)) return reject("assembly");
                h.col.push_back(j);
                h.val.push_back(c);
                sums[i]+=probe::abs(c);
                if (i!=j) sums[j]+=probe::abs(c);
            }
            h.ptr.push_back(int(h.col.size()));
        }
        R norm=detail::norm(sums);
        if (!(norm>0.) || !probe::isfinite(norm)) return reject("norm");
        Ids id(n);
        std::iota(id.begin(),id.end(),0);
        probe::index+=terms.size()+h.val.size()+rec.slots+n;
        if (!factor.analyze(h,empty,id,{},n,room)) return reject("symbolic");
        if (factor.val.size()+n!=size_t(rec.slots)) return reject("mismatch");
        probe::index+=rec.slots;
        if (!factor.factorize(h,empty,id,aux,0.,{})) return reject("factor");
        scale.resize(n);
        Vec fw(n,1.),bw(n);
        R max_fw=0.,max_bw=0.;
        for (int j=0;j<n;++j) {
            R inv=factor.inv[j];
            if (!(inv>0. && inv*norm<0x1p26)) return reject("pivot");
            scale[j]=probe::sqrt(inv);
            max_fw=std::max(max_fw,fw[j]*scale[j]);
            for (int k=factor.start[j];k<factor.start[j+1];++k)
                fw[factor.rows[k]]+=probe::abs(factor.val[k])*fw[j];
        }
        for (int j=n-1;j>=0;--j) {
            bw[j]=scale[j];
            for (int k=factor.start[j];k<factor.start[j+1];++k)
                bw[j]+=probe::abs(factor.val[k])*bw[factor.rows[k]];
            max_bw=std::max(max_bw,bw[j]);
        }
        probe::index+=2*rec.slots;
        R bound=norm*max_fw*max_bw;
        rec.condition=bound.x;
        if (!probe::isfinite(bound) || !(bound>0. && bound<=0x1p24)) return reject("condition");
        size_bound=std::max(R(1.),probe::sqrt(norm));
        rec.route="transformed";
        return true;
    }
    // T = perm^T L sqrt(D) perm. Vectors may include a dual tail,
    // which must be unchanged by both triangular maps.
    void forward(Vec& x) {
        auto before=probe::fp;
        int n=int(perm.size());
        for (int j=0;j<n;++j) aux[perm[j]]=x[j];
        for (int j=0;j<n;++j) {
            R a=aux[j];
            for (int k=factor.start[j];k<factor.start[j+1];++k)
                aux[factor.rows[k]]-=factor.val[k]*a;
            aux[j]=a*scale[j];
        }
        for (int j=0;j<n;++j) x[j]=aux[perm[j]];
        rec.tri+=probe::fp-before;
        probe::index+=rec.slots+2*n;
    }
    void transpose(const Vec& x,Vec& out,const Vec& left) {
        auto before=probe::fp;
        int n=int(perm.size());
        for (int j=0;j<n;++j) aux[perm[j]]=x[j]*scale[perm[j]];
        for (int j=n-1;j>=0;--j) {
            R v=aux[j];
            for (int k=factor.start[j];k<factor.start[j+1];++k)
                v-=factor.val[k]*aux[factor.rows[k]];
            aux[j]=v;
        }
        for (int j=0;j<n;++j) out[j]=aux[perm[j]];
        rec.tri+=probe::fp-before;
        probe::index+=rec.slots+2*n;
        for (int j=0;j<n;++j) out[j]*=left[j];
    }
};
