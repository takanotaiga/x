// Experimental one-shot presolver for v16 xqp. Not part of the default Solver.
#pragma once
#include "qp.hpp"
#include <cfenv>

namespace xqp::affine {
enum class Route { bypass, refused, fallback, reduced, fixed, farkas, recession };
struct Report {
    Route route=Route::bypass;
    int removed=0, retained_rows=0;
};

namespace impl {
struct Uncertain {};
inline void insist(bool b) { if (!b) throw Uncertain{}; }
inline bool supported_fp() {
#ifdef __FAST_MATH__
    return false;
#else
    volatile double tiny=std::numeric_limits<double>::min();
    volatile double half=tiny*.5;
    return std::numeric_limits<double>::is_iec559 && std::fegetround()==FE_TONEAREST
        && half>0. && half+half==tiny;
#endif
}

// Fail closed: a transformed coefficient, bound or offset must be exactly
// representable. Reject a lost bit even if a later addition might remove it.
// A deliberately narrow exponent range also protects product error checks.
inline double safe(double x) {
    insist(!x || (std::abs(x)>=0x1p-300 && std::abs(x)<=0x1p300));
    return x;
}
inline double two_sum(double a,double b,double& tail) {
    double s=a+b;
    insist(std::isfinite(s));
    double z=s-a;
    tail=(a-(s-z))+(b-z);
    insist(std::isfinite(tail));
    return s;
}
inline double plus(double a,double b) {
    double tail=0., s=two_sum(safe(a),safe(b),tail);
    insist(!tail);
    return safe(s);
}
inline double times(double a,double b) {
    double z=safe(safe(a)*safe(b));
    insist((z || !a || !b) && !std::fma(a,b,-z));
    return z;
}
inline double divide(double a,double b) {
    insist(b!=0.);
    double z=safe(safe(a)/safe(b));
    insist(times(b,z)==a);
    return z;
}
inline bool power(double x) {
    int e=0;
    return std::frexp(std::abs(x),&e)==.5 && e>=-11 && e<=13;
}

// Expansion arithmetic analogous to the solver's exact certificate check.
// All decisions below compare the exact stored values, not rounded dot products.
struct Sum {
    Vec parts;
    void term(double x) {
        insist(std::isfinite(x));
        if (!x) return;
        size_t w=0;
        for (double b:parts) {
            double tail=0.;
            x=two_sum(x,b,tail);
            if (tail) parts[w++]=tail;
        }
        parts.resize(w);
        if (x) parts.push_back(x);
    }
    void product(double a,double b) {
        insist(std::isfinite(a) && std::isfinite(b));
        if (!a || !b) return;
        double z=a*b;
        insist(std::isfinite(z) && std::abs(z)>=0x1p-960);
        term(std::fma(a,b,-z));
        term(z);
    }
    int sign() const {
        return parts.empty()?0:(parts.back()>0.?1:-1);
    }
    bool within(double tol) const {
        if (parts.empty()) return true;
        Sum t=*this;
        int side=sign();
        t.term(-side*tol);
        return side*t.sign()<=0;
    }
    double estimate() const {
        return std::accumulate(parts.begin(),parts.end(),0.);
    }
};
using Sums=std::vector<Sum>;
inline Sums residual(const Csr& p,const Csr& a,const Vec& q,
                     const Vec& x,const Vec& y,bool farkas) {
    Sums r(p.rows());
    if (!farkas) for (int i=0;i<p.rows();++i) {
        r[i].term(q[i]);
        for (int k=p.ptr[i];k<p.ptr[i+1];++k) {
            int j=p.col[k];
            r[i].product(p.val[k],x[j]);
            if (i!=j) r[j].product(p.val[k],x[i]);
        }
    }
    for (int i=0;i<a.rows();++i) if (y[i])
        for (int k=a.ptr[i];k<a.ptr[i+1];++k)
            r[a.col[k]].product(a.val[k],y[i]);
    return r;
}

// Exact KKT residual comparisons to a finite absolute tolerance, or exact
// ray identities (no tolerance). Input shapes must already have been checked.
inline bool verify(const Csr& p,const Csr& a,const Vec& q,const Vec& l,const Vec& u,
                   const Result& s,double tol) {
    int n=p.rows(),m=a.rows();
    if (s.status==Status::primal_infeasible) {
        const auto& v=s.certificate;
        if (v.size()!=size_t(m)) return false;
        Sum cost;
        for (int i=0;i<m;++i) if (v[i]) cost.product(v[i],v[i]>0.?u[i]:l[i]);
        if (cost.sign()>=0) return false;
        for (const auto& r:residual(p,a,q,{},v,true)) if (r.sign()) return false;
        return true;
    }
    if (s.status==Status::dual_infeasible) {
        const auto& d=s.certificate;
        if (d.size()!=size_t(n)) return false;
        Sum cost;
        for (int i=0;i<n;++i) cost.product(q[i],d[i]);
        if (cost.sign()>=0) return false;
        for (const auto& t:residual(p,a,Vec(n),d,Vec(m),false)) if (t.sign()) return false;
        for (int i=0;i<m;++i) {
            Sum z;
            for (int k=a.ptr[i];k<a.ptr[i+1];++k) z.product(a.val[k],d[a.col[k]]);
            if ((std::isfinite(l[i]) && z.sign()<0) ||
                (std::isfinite(u[i]) && z.sign()>0)) return false;
        }
        return true;
    }
    if (s.status!=Status::solved || s.x.size()!=size_t(n) || s.y.size()!=size_t(m) ||
        !std::isfinite(detail::norm(s.x)) || !std::isfinite(detail::norm(s.y))) return false;
    for (const auto& r:residual(p,a,q,s.x,s.y,false)) if (!r.within(tol)) return false;
    for (int i=0;i<m;++i) {
        Sum z;
        double scale=0.;
        for (int k=a.ptr[i];k<a.ptr[i+1];++k) {
            z.product(a.val[k],s.x[a.col[k]]);
            scale=std::max(scale,std::abs(a.val[k]));
        }
        const double y=s.y[i];
        bool interior=true;
        for (int side:{-1,1}) {
            const double bound=side<0?l[i]:u[i];
            if (!std::isfinite(bound)) {
                if (side*y>0.) return false;
                continue;
            }
            Sum slack=z;
            slack.term(-bound);
            if (side*slack.sign()>0 && !slack.within(tol*std::min(1.,scale))) return false;
            Sum projected=slack;
            projected.term(y);
            if (side*projected.sign()>0) {
                if (!slack.within(tol)) return false;
                interior=false;
            }
            if (side*y>0.) {
                Sum comp;
                for (double t:slack.parts) comp.product(t,y);
                if (!comp.within(tol)) return false;
            }
        }
        if (interior && std::abs(y)>tol) return false;
    }
    return true;
}

struct Entry { int i,j; double value; };
// Two stable counting passes. Each entry has at most one destination;
// repeated destinations are summed only if each step is representable.
inline Csr pack(std::vector<Entry>& v,int rows,int cols) {
    std::vector<Entry> temp(v.size());
    for (int phase=0;phase<2;++phase) {
        auto key=[&](const Entry& t){return phase?t.i:t.j;};
        Ids next(1+(phase?rows:cols));
        for (const auto& e:v) ++next[key(e)+1];
        std::partial_sum(next.begin(),next.end(),next.begin());
        for (const auto& e:v) temp[next[key(e)]++]=e;
        v.swap(temp);
    }
    Csr result;
    result.ptr.reserve(rows+1);
    result.col.reserve(v.size());
    result.val.reserve(v.size());
    size_t k=0;
    for (int i=0;i<rows;++i) {
        while (k<v.size() && v[k].i==i) {
            int j=v[k].j;
            double s=0.;
            do { s=plus(s,v[k++].value); } while (k<v.size() && v[k].i==i && v[k].j==j);
            if (s) { result.col.push_back(j); result.val.push_back(s); }
        }
        result.ptr.push_back(int(result.col.size()));
    }
    return result;
}
struct Edge {int row,from,to; double a,b;}; // a*x[from] + b*x[to]=rhs
inline bool candidate(const Csr& a,const Vec& l,const Vec& u,int i) {
    int k=a.ptr[i],width=a.ptr[i+1]-k;
    return l[i]==u[i] && std::isfinite(l[i]) && (width==1 || width==2)
        && power(a.val[k]) && (width==1 || power(a.val[k+1]));
}

struct Map {
    int n,m,dim=0;
    Ids group,kept;
    Vec base,scale;
    std::vector<Edge> tree;
    std::vector<bool> used;
    Map(int n_,int m_):n(n_),m(m_),group(n+1,-2),base(n+1),scale(n+1),used(m,false) {}
    void build(const Csr& a,const Vec& l,const Vec& u) {
        std::vector<std::vector<Edge>> graph(n+1);
        for (int i=0;i<m;++i) if (candidate(a,l,u,i)) {
            int k=a.ptr[i], j=a.col[k];
            if (a.ptr[i+1]==k+1) graph[n].push_back({i,n,j,0.,a.val[k]});
            else {
                int h=a.col[k+1];
                graph[j].push_back({i,j,h,a.val[k],a.val[k+1]});
                graph[h].push_back({i,h,j,a.val[k+1],a.val[k]});
            }
        }
        Ids depth(n+1),queue;
        queue.reserve(n+1);
        // Start at the anchor. Each disconnected, unanchored component
        // then gets an independent root. Extra edges remain constraints.
        for (int root=n;root>=0;--root) if (group[root]==-2) {
            if (root==n) group[root]=-1;
            else {group[root]=dim++;scale[root]=1.;}
            queue.clear(); queue.push_back(root);
            for (size_t k=0;k<queue.size();++k) {
                int i=queue[k];
                for (const auto& e:graph[i]) if (group[e.to]==-2) {
                    int j=e.to;
                    depth[j]=depth[i]+1;
                    insist(depth[j]<=32);
                    group[j]=group[i];
                    base[j]=divide(plus(l[e.row],-times(e.a,base[i])),e.b);
                    scale[j]=divide(-times(e.a,scale[i]),e.b);
                    insist(group[j]<0 || power(scale[j]));
                    tree.push_back(e); used[e.row]=true;
                    queue.push_back(j);
                }
            }
        }
    }
    Csr hessian(const Csr& p,const Vec& q,Vec& qr) const {
        std::vector<Entry> v;
        v.reserve(p.val.size());
        qr.assign(dim,0.);
        for (int i=0;i<n;++i) {
            int r=group[i];
            if (r>=0) qr[r]=plus(qr[r],times(scale[i],q[i]));
            for (int k=p.ptr[i];k<p.ptr[i+1];++k) {
                int j=p.col[k],s=group[j];
                double t=p.val[k];
                if (r>=0 && s>=0) {
                    double h=times(times(t,scale[i]),scale[j]);
                    if (i!=j && r==s) h=times(h,2.);
                    v.push_back({std::max(r,s),std::min(r,s),h});
                }
                // Each off-diagonal stored entry contributes to both
                // coordinates of P*c, including interactions with anchors.
                if (r>=0) qr[r]=plus(qr[r],times(scale[i],times(t,base[j])));
                if (i!=j && s>=0) qr[s]=plus(qr[s],times(scale[j],times(t,base[i])));
            }
        }
        return pack(v,dim,dim);
    }
    // Every non-tree edge is transformed. In particular a cycle can fix a
    // previously free root, or it can collapse to an impossible zero row.
    Csr constraints(const Csr& a,const Vec& l,const Vec& u,Vec& lr,Vec& ur,
                    int& conflict,double& sign) {
        std::vector<Entry> v;
        v.reserve(a.val.size());
        Vec lo,hi;
        Ids ids;
        for (int i=0;i<m;++i) if (!used[i]) {
            double ac=0.;
            for (int k=a.ptr[i];k<a.ptr[i+1];++k) {
                int j=a.col[k];
                ac=plus(ac,times(a.val[k],base[j]));
                if (group[j]>=0)
                    v.push_back({int(ids.size()),group[j],times(a.val[k],scale[j])});
            }
            ids.push_back(i);
            lo.push_back(std::isfinite(l[i])?plus(l[i],-ac):l[i]);
            hi.push_back(std::isfinite(u[i])?plus(u[i],-ac):u[i]);
        }
        Csr ar=pack(v,int(ids.size()),dim);
        int count=ar.rows();
        for (int i=0;i<count;++i) {
            if (ar.ptr[i]==ar.ptr[i+1]) {
                if (lo[i]>0 || hi[i]<0) {
                    conflict=ids[i]; sign=lo[i]>0?-1.:1.;
                    return {};
                }
                continue;
            }
            lr.push_back(lo[i]); ur.push_back(hi[i]); kept.push_back(ids[i]);
            ar.ptr[kept.size()]=ar.ptr[i+1];
        }
        ar.ptr.resize(kept.size()+1);
        return ar;
    }
    void balance(const Csr& p,const Csr& a,const Vec& q,const Vec& x,Vec& y,bool ray) const {
        auto r=residual(p,a,q,x,y,ray);
        for (auto it=tree.rbegin();it!=tree.rend();++it) {
            const auto& e=*it;
            // A rounded multiplier is only a proposal. Recompute every
            // stationarity component with the actual value after lifting.
            double t=-r[e.to].estimate()/e.b;
            insist(std::isfinite(t));
            y[e.row]=t;
            if (e.from!=n) r[e.from].product(e.a,t);
        }
    }
    Result lift(const Csr& p,const Csr& a,const Vec& q,Result s) const {
        bool ray=s.status==Status::primal_infeasible;
        bool recession=s.status==Status::dual_infeasible;
        insist(ray || recession || s.status==Status::solved);
        Vec x(n),y(m);
        if (!ray) {
            const auto& v=recession?s.certificate:s.x;
            insist(v.size()==size_t(dim));
            for (int i=0;i<n;++i) {
                if (group[i]<0) x[i]=recession?0.:base[i];
                else {
                    double t=times(scale[i],v[group[i]]);
                    // The reduced data were exact. A stored solution may
                    // need rounding; the original KKT guard is mandatory.
                    x[i]=recession?t:safe(base[i]+t);
                }
            }
        }
        if (!recession) {
            const auto& v=ray?s.certificate:s.y;
            insist(v.size()==kept.size());
            for (size_t i=0;i<v.size();++i) y[kept[i]]=v[i];
            balance(p,a,q,x,y,ray);
        }
        s.x.assign(n,0.); s.y.assign(m,0.); s.certificate.clear();
        if (ray) s.certificate=std::move(y);
        else if (recession) s.certificate=std::move(x);
        else {s.x=std::move(x);s.y=std::move(y);}
        return s;
    }
};
} // namespace impl

// One-shot call. Never mutates inputs or the base solver. All allocations,
// substitutions, checks and failed attempts belong inside any future timing.
inline Result solve(const Csr& p,const Csr& a,const Vec& q,const Vec& l,const Vec& u,
                    Options opt={},Report* diagnostics=nullptr) {
    Report local;
    Report& report=diagnostics?*diagnostics:local;
    report={};
    auto baseline=[&]() {
        auto s=Solver(p,a,opt).solve(q,l,u);
        // A speculative failure must not leak a stale witness. Also
        // recheck any fallback certificate before exposing it here.
        bool ray=s.status==Status::primal_infeasible || s.status==Status::dual_infeasible;
        if (!ray) s.certificate.clear();
        if (ray || (report.route==Route::fallback && s.status==Status::solved)) {
            bool valid=false;
            try { valid=impl::supported_fp() && impl::verify(p,a,q,l,u,s,std::min(opt.abs_tol,1e-6)); }
            catch (const impl::Uncertain&) {}
            if (!valid) {s.status=Status::numerical;s.certificate.clear();}
        }
        return s;
    };
    if (p.ptr.size()<2 || a.ptr.empty() || p.ptr.size()>8193 || a.ptr.size()>65537 ||
        a.val.size()>1000000 || p.val.size()>1000000 ||
        a.ptr.size()!=l.size()+1 || l.size()!=u.size() || p.ptr.size()!=q.size()+1 ||
        !(opt.abs_tol>0.) || !std::isfinite(opt.abs_tol) || !(opt.rel_tol>=0.) ||
        !std::isfinite(opt.rel_tol) || opt.max_admm<1 || opt.max_newton<0) return baseline();
    const int n=p.rows(),m=a.rows();
    // No access through unvalidated matrix offsets during the cheap gate.
    int possible=0;
    for (int i=0;i<m;++i) if (l[i]==u[i]) ++possible;
    if (possible*4<n || !impl::supported_fp()) return baseline();
    p.validate(n,true); a.validate(n,false);
    if (!std::isfinite(detail::norm(q))) throw std::invalid_argument("bad q");
    int count=0;
    for (int i=0;i<m;++i) {
        if (!(l[i]<=u[i]) || l[i]==inf || u[i]==-inf) throw std::invalid_argument("bad bounds");
        count+=impl::candidate(a,l,u,i);
    }
    if (count*4<n) return baseline();
    report.route=Route::refused;
    try {
        impl::Map map(n,m);
        map.build(a,l,u);
        report.removed=n-map.dim;
        impl::insist(report.removed*4>=n);
        Vec lr,ur,qr;
        int conflict=-1;
        double sign=0.;
        Csr ar=map.constraints(a,l,u,lr,ur,conflict,sign);
        report.retained_rows=int(map.kept.size());
        Result s;
        if (conflict>=0) {
            s.status=Status::primal_infeasible;
            s.x.assign(n,0.); s.y.assign(m,0.);
            s.certificate.assign(m,0.);
            s.certificate[conflict]=sign;
            map.balance(p,a,q,{},s.certificate,true);
        } else {
            if (map.dim) {
                Csr pr=map.hessian(p,q,qr);
                report.route=Route::fallback;
                // The base method combines absolute and relative tests.
                // Reserve a margin for lifting and original-unit checks.
                auto inner=opt;
                inner.abs_tol=std::min(opt.abs_tol,1e-6)*.25;
                inner.rel_tol=0.;
                impl::insist(inner.abs_tol>0.);
                s=Solver(std::move(pr),std::move(ar),inner).solve(qr,lr,ur);
            } else s.status=Status::solved;
            report.route=Route::fallback;
            s=map.lift(p,a,q,std::move(s));
        }
        report.route=Route::fallback;
        impl::insist(impl::verify(p,a,q,l,u,s,std::min(opt.abs_tol,1e-6)));
        report.route=s.status==Status::primal_infeasible?Route::farkas:
                     s.status==Status::dual_infeasible?Route::recession:
                     map.dim?Route::reduced:Route::fixed;
        return s;
    } catch (const impl::Uncertain&) {
        // Destroy private state before constructing an unmodified solver.
    } catch (const std::bad_alloc&) {
        // Avoid retaining the trial allocation during fallback.
    }
    return baseline();
}
} // namespace xqp::affine
