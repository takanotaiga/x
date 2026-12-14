// An opt-in, matrix-free bounded trial. The original solver is unchanged.
#pragma once
#include "qp.hpp"
#include <optional>
#include <cfenv>

namespace xqp::trial {
struct Stats {
    bool attempted=false, accepted=false, fallback=false, reused=false;
    int iterations=0, factorizations=0, full_scans=0, audits=0;
    std::uint64_t row_visits=0, row_changes=0, gradient_products=0;
};

class Solver {
    Csr p, a;
    Options opt;
    int n=0, m=0;
    bool eligible=false, diagonal=true, positive=false;
    Vec inv, metric, row_scale, row_inverse, direction;
    Ids eq_pivot, cover;
    Vec last_x,last_y;
    std::optional<xqp::Solver> ordinary;
    static constexpr double low=0x1p-24, high=0x1p16;
    double tol;

    bool plan() {
        if (n<24 || n>65536 || m<1 || m>8LL*n || !opt.max_newton ||
            p.val.size()+a.val.size()>2500000 ||
            size_t(n)*16+size_t(m)*9+a.val.size()>opt.max_profile ||
            tol<1e-12 || std::fegetround()!=FE_TONEAREST) return false;
        if (n>384 && (p.val.size()>size_t(24)*n || a.val.size()>size_t(48)*n))
            return false;
        Vec radius(n), d(n);
        inv.resize(n);
        for (int i=0;i<n;++i) {
            for (int k=p.ptr[i];k<p.ptr[i+1];++k) {
                const int j=p.col[k];
                const double v=std::abs(p.val[k]);
                if (v && (v<low || v>high)) return false;
                if (i==j) d[i]=v;
                else if (v) {
                    diagonal=false;
                    radius[i]+=v;
                    radius[j]+=v;
                }
            }
        }
        positive=true;
        for (int i=0;i<n;++i) {
            // Strict diagonal dominance suffices for a positive lower bound.
            if (!(d[i] > (1.+1e-7)*radius[i]+low)) positive=false;
            if (d[i]+radius[i]<low) return false;
            inv[i]=1./std::max(d[i],.625*(d[i]+radius[i]));
        }
        bool only_boxes=true;
        metric.resize(m); row_inverse.resize(m); row_scale.resize(m);
        direction.resize(a.val.size());
        for (int i=0;i<m;++i) {
            double h=0., scale=0.;
            for (int k=a.ptr[i];k<a.ptr[i+1];++k) {
                const double v=std::abs(a.val[k]);
                if (v && (v<low || v>high)) return false;
                int j=a.col[k];
                direction[k]=a.val[k]*inv[j];
                h+=a.val[k]*direction[k];
                scale=std::max(scale,v);
            }
            if (!(h>=1.e-12 && h<=1.e12)) return false;
            row_scale[i]=std::min(1.,scale);
            metric[i]=h; row_inverse[i]=1./h;
            if (a.ptr[i+1]-a.ptr[i]>1) only_boxes=false;
        }
        // Leave v16's exact separable branch and small matching blocks alone.
        if (only_boxes && diagonal) return false;
        if (n==2LL*m && a.val.size()==size_t(n) && p.val.size()<=size_t(n+m))
            return false;
        return true;
    }

    // Require a bounded-below objective if feasible: positive curvature or
    // a finite singleton interval on every variable. Equalities need a
    // private, nonzero pivot column not used by another equality.
    bool bounds(const Vec& q,const Vec& l,const Vec& u,Vec& lo,Vec& hi) {
        if (std::fegetround()!=FE_TONEAREST || detail::norm(q)>high) return false;
        Ids use(n,0);
        eq_pivot.assign(m,-1);
        if (!positive) cover.assign(n,0);
        for (int i=0;i<m;++i) {
            if ((std::isfinite(l[i]) && std::abs(l[i])>high) ||
                (std::isfinite(u[i]) && std::abs(u[i])>high)) return false;
            if (!positive && a.ptr[i+1]==a.ptr[i]+1 &&
                std::isfinite(l[i]) && std::isfinite(u[i])) cover[a.col[a.ptr[i]]]=1;
            if (l[i]==u[i]) {
                for (int k=a.ptr[i];k<a.ptr[i+1];++k) if (a.val[k]) ++use[a.col[k]];
            } else {
                // A tiny inward offset buys slack for the final existence
                // check. It is NOT present in the KKT acceptance test.
                const double delta=std::min(1.e-9,tol/16.)*row_scale[i];
                lo[i]+=delta; hi[i]-=delta;
                if (!(lo[i]<hi[i])) return false;
            }
        }
        if (!positive && std::find(cover.begin(),cover.end(),0)!=cover.end()) return false;
        for (int i=0;i<m;++i) if (l[i]==u[i]) {
            int best=-1;
            for (int k=a.ptr[i];k<a.ptr[i+1];++k)
                if (a.val[k] && use[a.col[k]]==1 &&
                    (best<0 || std::abs(a.val[k])>std::abs(a.val[best]))) best=k;
            if (best<0) return false;
            eq_pivot[i]=best;
        }
        return true;
    }

    // Posterior screen, never a stopping test on the shifted bounds alone.
    // Accumulate in wider precision and leave a forward-error envelope.
    bool audit(const Vec& q,const Vec& l,const Vec& u,const Result& r) const {
        using R=long double;
        constexpr R eps=std::numeric_limits<R>::epsilon();
        const auto& x=r.x; const auto& y=r.y;
        if (detail::norm(x)>high || detail::norm(y)>high) return false;
        std::vector<R> grad(q.begin(),q.end()), cost(n), repair(n);
        Ids terms(n,1);
        for (int i=0;i<n;++i) {
            cost[i]+=std::abs(R(q[i]));
            for (int k=p.ptr[i];k<p.ptr[i+1];++k) {
                const int j=p.col[k];
                const R c=p.val[k];
                grad[i]+=c*x[j]; cost[i]+=std::abs(c*x[j]); ++terms[i];
                if (i!=j) {
                    grad[j]+=c*x[i]; cost[j]+=std::abs(c*x[i]); ++terms[j];
                }
            }
        }
        for (int pass=0;pass<2;++pass) for (int i=0;i<m;++i) {
            if ((pass==0)!=(l[i]==u[i])) continue;
            R z=0., absolute=0., guard=0.;
            for (int k=a.ptr[i];k<a.ptr[i+1];++k) {
                const int j=a.col[k];
                const R c=a.val[k];
                z+=c*x[j]; absolute+=std::abs(c*x[j]);
                guard+=std::abs(c)*repair[j];
                grad[j]+=c*y[i]; cost[j]+=std::abs(c*y[i]); ++terms[j];
            }
            const R err=16*eps*(a.ptr[i+1]-a.ptr[i]+4)*(1+absolute);
            const R margin=err+2*guard;
            if (!pass) {
                const int k=eq_pivot[i];
                const R resid=std::abs(z-l[i])+err;
                if (!(resid<=tol*row_scale[i]/2)) return false;
                repair[a.col[k]]=2*resid/std::abs(R(a.val[k]));
            } else {
                // A real feasible point is obtained by simultaneously
                // correcting each private equality coordinate; bound its
                // possible displacement in every interval.
                if (!(z-l[i]>=margin && u[i]-z>=margin)) return false;
            }
            if (y[i]!=0.) {
                const double b=y[i]>0 ? u[i]:l[i];
                if (!std::isfinite(b)) return false;
                const R slack=std::abs(z-b)+err;
                if (!(slack<=tol*.5 && std::abs(R(y[i]))*slack<=tol*.5)) return false;
            }
        }
        for (int j=0;j<n;++j) {
            const R err=16*eps*(terms[j]+4)*(1+cost[j]);
            if (!(std::abs(grad[j])+err<=tol*.5)) return false;
        }
        return true;
    }

    bool attempt(const Vec& q,const Vec& l,const Vec& u,Result& r) {
        Vec lo=l,hi=u;
        if (!bounds(q,l,u,lo,hi)) return false;
        stats.attempted=true;
        auto& x=r.x; auto& y=r.y;
        if (!last_x.empty()) { x=last_x; y=last_y; stats.reused=true; }
        else { x.assign(n,0.); y.assign(m,0.); }
        Vec shadow=q, work(n);
        for (int i=0;i<m;++i) if (y[i]) a.add(i,y[i],shadow);
        for (int j=0;j<n;++j) shadow[j]*=-inv[j];
        Ids live;
        live.reserve(m);
        const int cap=std::min(144,opt.max_admm);
        double anchor=inf;
        for (int tick=1;tick<=cap;++tick) {
            ++stats.iterations;
            const bool full=tick<=3 || tick%4==0 || tick==cap;
            double travel=0.;
            if (!diagonal) { p.symmetric_product(x,work); ++stats.gradient_products; }
            for (int j=0;j<n;++j) {
                const double next=diagonal ? shadow[j]:shadow[j]+(x[j]-inv[j]*work[j]);
                if (!std::isfinite(next) || std::abs(next)>high) return false;
                travel=std::max(travel,std::abs(next-x[j]));
                x[j]=next;
            }
            if (full) { ++stats.full_scans; live.clear(); }
            const int count=full?m:int(live.size());
            stats.row_visits+=count;
            for (int w=0;w<count;++w) {
                const int i=full?w:live[w];
                const double z=a.dot(i,x)+metric[i]*y[i];
                const double next=(z-std::clamp(z,lo[i],hi[i]))*row_inverse[i];
                if (!std::isfinite(next) || std::abs(next)>high) return false;
                const double dy=y[i]-next;
                if (full && (next!=0. || l[i]==u[i])) live.push_back(i);
                if (!dy) continue;
                ++stats.row_changes;
                travel=std::max(travel,std::abs(dy));
                y[i]=next;
                for (int k=a.ptr[i];k<a.ptr[i+1];++k) {
                    const int j=a.col[k];
                    const double step=direction[k]*dy;
                    shadow[j]+=step; x[j]+=step;
                }
            }
            if (!full) continue;
            if (tick==8) anchor=travel;
            if (tick==48 && travel>.25*anchor && travel>tol) return false;
            if (travel <= tol/32 || tick==cap) {
                ++stats.audits;
                if (audit(q,l,u,r)) {
                    r.status=Status::solved; r.sweeps=tick;
                    stats.accepted=true;
                    last_x=x; last_y=y;
                    return true;
                }
                if (stats.audits>=3) return false;
            }
        }
        return false;
    }

public:
    Stats stats;
    Solver(Csr P,Csr A,Options o={}):p(std::move(P)),a(std::move(A)),opt(o),
        tol(std::min(1e-6,o.abs_tol)) {
        if (p.ptr.size()<2 || a.ptr.empty() ||
            p.ptr.size()+a.ptr.size()>=size_t(std::numeric_limits<int>::max()) ||
            !std::isfinite(o.abs_tol) || !std::isfinite(o.rel_tol) ||
            o.abs_tol<=0 || o.rel_tol<0 || o.max_admm<1 || o.max_newton<0)
            throw std::invalid_argument("invalid dimensions or settings");
        n=p.rows(); m=a.rows();
        p.validate(n,true); a.validate(n,false);
        eligible=plan();
        if (!eligible) ordinary.emplace(std::move(p),std::move(a),opt);
    }
    Result solve(const Vec& q,const Vec& l,const Vec& u) {
        stats={};
        if (q.size()!=size_t(n) || l.size()!=size_t(m) || u.size()!=size_t(m) ||
            !std::isfinite(detail::norm(q))) throw std::invalid_argument("bad vectors");
        for (int i=0;i<m;++i)
            if (!(l[i]<=u[i]) || l[i]==inf || u[i]==-inf)
                throw std::invalid_argument("invalid bounds");
        Result r;
        if (eligible && attempt(q,l,u,r)) { ordinary.reset(); return r; }
        last_x.clear(); last_y.clear();
        stats.fallback=stats.attempted;
        if (!ordinary) ordinary.emplace(p,a,opt);
        r=ordinary->solve(q,l,u);
        stats.factorizations=r.factorizations;
        return r;
    }
};
} // namespace xqp::trial
