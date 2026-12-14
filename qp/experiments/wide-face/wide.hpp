#pragma once
// C++20 opt-in exact KKT recovery. No change to xqp or certified-face.
#include "../certified-face/face.hpp"

namespace xqp::wide {
using objective::AssumePSD;
using Word=std::uint32_t;
using Long=std::uint64_t;
using Words=std::vector<Word>;
constexpr int max_n=96, max_m=2048, prime_limit=216;
constexpr size_t max_words=(prime_limit*30+31)/32;

// Unsimplified rational coordinates: sign and little-endian 32-bit
// magnitude, divided by the same positive denominator. Zero has no limbs.
struct Integer {
    Words limb;
    bool negative=false;
};
struct Witness {
    Words denominator;
    std::vector<Integer> x,y;
};
struct Trace {
    int sets=0, images=0, bad_pivots=0, swaps=0, checked=0;
    int oversized=0, singular=0, wrong_face=0, capped=0, overflow=0;
    int winning_mode=-1;
};
struct Report {
    std::optional<Witness> witness;
    std::optional<Status> stock;
    Trace trace;
};

namespace detail {
using Z=objective::proof::D<288>;

// Each conversion chunk below 2^960 is assembled with exact exponent
// shifts of at most 928. Grouping avoids a 52-bit mantissa overhead
// on every limb multiplication in the dyadic checker.
inline Z integer(const Words& limb) {
    Z s;
    for (int j=int(limb.size())-1; j>=0; --j) {
        if (j%30==29) s=s*Z(0x1p960);
        if (limb[j]) s+=Z(std::ldexp(double(limb[j]),32*(j%30)));
    }
    return s;
}
inline Z signed_value(const Integer& v) {
    Z z=integer(v.limb);
    return v.negative ? -z : z;
}
inline bool canonical(const Words& v) {
    return v.size()<=max_words && (v.empty() || v.back());
}
inline bool canonical(const Integer& z) {
    return canonical(z.limb) && (!z.negative || !z.limb.empty());
}
inline bool check(const Csr& p,const Csr& a,const Vec& q,const Vec& l,
                  const Vec& u,const Witness& w) {
    if (w.x.size()!=q.size() || w.y.size()!=l.size() ||
        w.denominator.empty() || !canonical(w.denominator)) return false;
    Z d=integer(w.denominator);
    std::vector<Z> x,g;
    for (int i=0; i<p.rows(); ++i) {
        if (!canonical(w.x[i])) return false;
        x.push_back(signed_value(w.x[i]));
        g.push_back(d*Z(q[i]));
    }
    for (int i=0; i<p.rows(); ++i)
        for (int k=p.ptr[i]; k<p.ptr[i+1]; ++k) {
            int j=p.col[k];
            g[i]+=Z(p.val[k])*x[j];
            if (i!=j) g[j]+=Z(p.val[k])*x[i];
        }
    for (int i=0; i<a.rows(); ++i) {
        if (!canonical(w.y[i])) return false;
        Z y=signed_value(w.y[i]), ax;
        for (int k=a.ptr[i]; k<a.ptr[i+1]; ++k) {
            int j=a.col[k];
            ax+=Z(a.val[k])*x[j];
            if (y.sign()) g[j]+=Z(a.val[k])*y;
        }
        if (l[i]!=-inf && (ax-Z(l[i])*d).sign()<0) return false;
        if (u[i]!= inf && (ax-Z(u[i])*d).sign()>0) return false;
        if (y.sign()) {
            double b=y.sign()>0 ? u[i] : l[i];
            if (!std::isfinite(b) || (ax-Z(b)*d).sign()) return false;
        }
    }
    return std::all_of(g.begin(),g.end(),[](const Z& z){return !z.sign();});
}

// All moduli lie in (2^29,2^30); products and digit operations < 2^63.
inline const Words& primes() {
    static const Words list=[] {
        Words v;
        for (Word p=(Word(1)<<30)-1; p>(Word(1)<<29) && v.size()<prime_limit; p-=2) {
            bool ok=true;
            for (Word d=3; d*d<=p; d+=2) if (p%d==0) {ok=false; break;}
            if (ok) v.push_back(p);
        }
        if (v.size()!=prime_limit) throw std::logic_error("not enough primes");
        return v;
    }();
    return list;
}
inline Word power(Word a, Word e, Word p) {
    Word v=1;
    for (; e; e>>=1) {
        if (e&1) v=Word(Long(v)*a%p);
        a=Word(Long(a)*a%p);
    }
    return v;
}
inline Word mod(const Words& z,Word p) {
    Long t=0;
    for (auto i=z.rbegin(); i!=z.rend(); ++i) t=((t<<32)+*i)%p;
    return Word(t);
}
inline void add_multiple(Words& z,const Words& b,Word k) {
    if (!k) return;
    if (z.size()>b.size()) throw std::logic_error("noncanonical CRT");
    z.resize(b.size());
    Long carry=0;
    for (size_t i=0; i<b.size(); ++i) {
        Long t=Long(b[i])*k+z[i]+carry;
        z[i]=Word(t); carry=t>>32;
    }
    if (carry) z.push_back(Word(carry));
}
inline Integer centered(const Words& z,const Words& m) {
    // 0 <= z < m: choose the smaller magnitude of z and m-z.
    Words other=m;
    Long borrow=0;
    for (size_t i=0; i<m.size(); ++i) {
        Long v=Long(m[i])-(i<z.size()?z[i]:0)-borrow;
        other[i]=Word(v); borrow=v>>63;
    }
    if (borrow) throw std::logic_error("CRT residue out of range");
    while (!other.empty() && !other.back()) other.pop_back();
    if (other.size()<z.size() || (other.size()==z.size() &&
        std::lexicographical_compare(other.rbegin(),other.rend(),z.rbegin(),z.rend())))
        return {std::move(other),true};
    return {z,false};
}

struct Crt {
    Words modulus{1};
    std::vector<Words> residues;
    explicit Crt(int size):residues(size) {}
    void append(const Words& r,Word p) {
        Word inv=power(mod(modulus,p),p-2,p);
        if (!inv || r.size()!=residues.size()) throw std::logic_error("bad CRT input");
        for (size_t j=0; j<r.size(); ++j) {
            auto& z=residues[j];
            Word k=Word(Long(inv)*(r[j]+p-mod(z,p))%p);
            add_multiple(z,modulus,k);
        }
        Words next;
        add_multiple(next,modulus,p);
        modulus.swap(next);
    }
    Witness lift(int n,int m,const Ids& active) const {
        auto d=centered(residues.back(),modulus);
        Witness w{std::move(d.limb),std::vector<Integer>(n),std::vector<Integer>(m)};
        auto entry=[&](int j) {
            auto v=centered(residues[j],modulus);
            if (d.negative && !v.limb.empty()) v.negative=!v.negative;
            return v;
        };
        for (int j=0; j<n; ++j) w.x[j]=entry(int(active.size())+j);
        for (int j=0; j<int(active.size()); ++j) w.y[active[j]]=entry(j);
        return w;
    }
};

struct Cell {
    int col, exponent;
    Long odd;
    bool neg;
};
struct Row {
    std::vector<Cell> cells;
    int lo=1024, hi=-1075;
    void add(int j,double v) {
        if (!v) return;
        Long bits=std::bit_cast<Long>(v);
        int e=int((bits>>52)&2047);
        Long mantissa=(bits&((Long(1)<<52)-1)) | (e ? Long(1)<<52 : 0);
        int trailing=std::countr_zero(mantissa);
        int exponent=(e ? e-1075 : -1074)+trailing;
        cells.push_back({j,exponent,mantissa>>trailing,v<0});
        lo=std::min(lo,exponent);
        hi=std::max(hi,std::ilogb(std::abs(v)));
    }
    int bits() const {
        if (cells.empty()) return 1;
        // Absolute row sum including the RHS is strictly less than 2^bits.
        return hi-lo+1+int(std::bit_width(cells.size()-1));
    }
    void load(Words& row,Word p) const {
        for (const Cell& c:cells) {
            Word v=Word((c.odd%p)*power(2,Word(c.exponent-lo),p)%p);
            row[c.col]=c.neg && v ? p-v : v;
        }
    }
};

// Columns are [y_active, x], to expose sparse singleton pivots before P.
// Row scaling includes the RHS, so all Cramer determinants are integers.
struct System {
    std::vector<Row> rows;
    int bits=0;
    System(const Csr& p,const Csr& a,const Vec& q,const Vec& l,const Vec& u,
           const Ids& side,const Ids& active) {
        int n=p.rows(), k=int(active.size()), count=n+k;
        rows.resize(count);
        for (int i=0; i<n; ++i) {
            for (int j=p.ptr[i]; j<p.ptr[i+1]; ++j) {
                int c=p.col[j];
                rows[i].add(k+c,p.val[j]);
                if (c!=i) rows[c].add(k+i,p.val[j]);
            }
            rows[i].add(count,-q[i]);
        }
        for (int r=0; r<k; ++r) {
            int i=active[r];
            for (int j=a.ptr[i]; j<a.ptr[i+1]; ++j) {
                rows[a.col[j]].add(r,a.val[j]);
                rows[n+r].add(k+a.col[j],a.val[j]);
            }
            rows[n+r].add(count,side[i]>0 ? u[i] : l[i]);
        }
        for (const auto& r:rows) bits+=r.bits();
    }

    // Gaussian elimination returns determinant times solution, and determinant.
    // Singular images are ignored, never treated as evidence of infeasibility.
    Words image(Word p,Trace& trace) const {
        int n=int(rows.size());
        std::vector<Words> a(n,Words(n+1));
        for (int i=0; i<n; ++i) rows[i].load(a[i],p);
        Word det=1;
        for (int j=0; j<n; ++j) {
            int pivot=j;
            while (pivot<n && !a[pivot][j]) ++pivot;
            if (pivot==n) return {};
            if (pivot!=j) {
                std::swap(a[j],a[pivot]);
                det=p-det; ++trace.swaps;
            }
            auto& row=a[j];
            det=Word(Long(det)*row[j]%p);
            Word inv=power(row[j],p-2,p);
            for (int t=j+1; t<=n; ++t) row[t]=Word(Long(row[t])*inv%p);
            for (int i=j+1; i<n; ++i) if (Word factor=a[i][j]) {
                for (int t=j+1; t<=n; ++t) {
                    Word v=Word(Long(factor)*row[t]%p);
                    auto& z=a[i][t];
                    z=z>=v ? z-v : z+p-v;
                }
            }
        }
        Words result(n+1);
        result[n]=det;
        for (int j=n-1; j>=0; --j) {
            Word v=Word(Long(det)*a[j][n]%p);
            for (int t=j+1; t<n; ++t) {
                Word w=Word(Long(a[j][t])*result[t]%p);
                v=v>=w ? v-w : v+p-w;
            }
            result[j]=v;
        }
        return result;
    }
};

// For a validated problem and signed face. This is only a proposal. Any
// returned pair must pass the independent integer KKT check above.
inline std::optional<Witness> recover(const Csr& p,const Csr& a,const Vec& q,
                   const Vec& l,const Vec& u,const Ids& side,Trace& trace) {
    ++trace.sets;
    Ids active;
    for (int i=0; i<a.rows(); ++i) if (side[i]) {
        if (!std::isfinite(side[i]>0 ? u[i] : l[i])) {
            ++trace.wrong_face; return {};
        }
        active.push_back(i);
    }
    const int n=p.rows();
    if (int(active.size())>n) { ++trace.oversized; return {}; }
    System system(p,a,q,l,u,side,active);
    Crt crt(int(system.rows.size())+1);
    int bad=0, valid=0;
    for (Word prime:primes()) {
        ++trace.images;
        auto r=system.image(prime,trace);
        if (r.empty()) {
            ++trace.bad_pivots;
            if (++bad==3) { ++trace.singular; return {}; }
            continue;
        }
        crt.append(r,prime);
        ++valid;
        // Hadamard with l1 row bounds, including each possible RHS
        // substitution. Once M > 2^(bits+1) further images cannot help.
        bool complete=valid*29>=system.bits+1;
        if (!complete && (valid&(valid-1)) && valid+bad<prime_limit) continue;
        ++trace.checked;
        Witness w=crt.lift(n,a.rows(),active);
        try {
            if (check(p,a,q,l,u,w)) return w;
        } catch (objective::proof::TooWide&) { ++trace.overflow; return {}; }
        if (complete) { ++trace.wrong_face; return {}; }
    }
    ++trace.capped;
    return {};
}
} // namespace detail

inline bool verify(AssumePSD,const Csr& p,const Csr& a,const Vec& q,
                   const Vec& l,const Vec& u,const Witness& w) {
    objective::proof::Gate<288>{p,a,q,l,u,0,{},{},{},{}}.validate();
    if (p.rows()>max_n || a.rows()>max_m) return false;
    try { return detail::check(p,a,q,l,u,w); }
    catch (objective::proof::TooWide&) { return false; }
}

inline Report solve(AssumePSD,const Csr& p,const Csr& a,const Vec& q,
                    const Vec& l,const Vec& u) {
    objective::proof::Gate<288>{p,a,q,l,u,0,{},{},{},{}}.validate();
    Report r;
    if (p.rows()>max_n || a.rows()>max_m) return r;
    auto raw=Solver(p,a).solve(q,l,u);
    r.stock=raw.status;
    if (raw.status!=Status::solved || raw.x.size()!=q.size() ||
        raw.y.size()!=l.size() || !objective::proof::Gate<288>::finite(raw.x) ||
        !objective::proof::Gate<288>::finite(raw.y)) return r;
    std::vector<Ids> seen;
    for (int mode=0; mode<4; ++mode) {
        auto side=face::impl::choose(a,l,u,raw,mode);
        if (std::find(seen.begin(),seen.end(),side)!=seen.end()) continue;
        seen.push_back(side);
        r.witness=detail::recover(p,a,q,l,u,side,r.trace);
        if (r.witness) { r.trace.winning_mode=mode; break; }
    }
    return r;
}
} // namespace xqp::wide
