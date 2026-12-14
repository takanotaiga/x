#pragma once
// Experimental cold-start wrapper for a bounded subset of convex QPs.
// Input follows ../network/problem.hpp, except that P is instead checked
// for scaled diagonal dominance and supported equalities are permitted.
#include "../network/network.hpp"
#include "../../qp.hpp"
#include <limits>

namespace quotient {
using network::Problem;
using network::max_m;
using network::max_n;
using network::terms;
enum class Code { ok, domain, curvature, relation, inconsistent, projection,
                  phase, reduced, original, unsupported };
constexpr double infinity=std::numeric_limits<double>::infinity();

// Power-of-two diagonal scaling T. Require exact exponent shifts, symmetry
// and a lower Gershgorin margin. nextafter rounds each subtraction down
// conservatively under ordinary IEC 60559 binary64, without fast-math.
inline double margin(const Problem& d, const int* exponent) {
    double mu=infinity;
    for (int i=0; i<d.n; ++i) {
        double sum=0.;
        for (int j=0; j<d.n; ++j) {
            double v=d.p[i*d.n+j];
            if (!std::isfinite(v) || v!=d.p[j*d.n+i]) return 0.;
            int shift=exponent[i]+exponent[j];
            double z=std::scalbn(v,shift);
            if (!std::isfinite(z) || std::scalbn(z,-shift)!=v) return 0.;
            sum=std::nextafter(sum+(j==i ? z : -std::abs(z)),-infinity);
        }
        if (!(sum>0. && std::isfinite(sum))) return 0.;
        mu=std::min(mu,sum);
    }
    return std::scalbn(1.,std::ilogb(mu));
}

inline int stock(const Problem& d, double* x, double* y, double tol,
                 double objective_divisor=1.) {
    xqp::Csr p,a;
    for (int i=0; i<d.n; ++i) {
        for (int j=0; j<=i; ++j) if (double v=d.p[j*d.n+i]) {
            p.col.push_back(j); p.val.push_back(v/objective_divisor);
        }
        p.ptr.push_back(int(p.col.size()));
    }
    for (int i=0; i<d.m; ++i) {
        const auto& r=d.rows[i];
        a.col.insert(a.col.end(),r.col,r.col+r.size);
        a.val.insert(a.val.end(),r.val,r.val+r.size);
        a.ptr.push_back(int(a.col.size()));
    }
    xqp::Options opt;
    opt.abs_tol=opt.rel_tol=tol;
    xqp::Solver solver(std::move(p),std::move(a),opt);
    xqp::Vec q(d.q,d.q+d.n);
    for (double& v:q) v/=objective_divisor;
    auto r=solver.solve(q,{d.l,d.l+d.m},{d.u,d.u+d.m});
    if (r.status!=xqp::Status::solved) return int(r.status);
    std::copy_n(r.x.data(),d.n,x);
    for (int i=0; i<d.m; ++i) y[i]=r.y[i]*objective_divisor;
    return 0;
}

class Cold {
    struct Merge { int row, n, index[max_n]; double pivot; };
    Merge history[max_n];
    int root[max_n], index[max_n], source[max_m], merges=0;
    double offset[max_n], divisor[max_m], cost=1.;
    static double grid(double v) { return std::scalbn(std::round(std::scalbn(v,45)),-45); }

    Code link(const Problem& d, int i) {
        const auto& a=d.rows[i];
        if (a.size!=2) return Code::unsupported;
        int j=a.col[0], k=a.col[1];
        double s=a.val[0]*scale[j];
        if (s!=-a.val[1]*scale[k] || !std::isfinite(s) || s==0. ||
            std::abs(s)!=std::scalbn(1.,std::ilogb(std::abs(s)))) return Code::unsupported;
        double h=d.l[i]/s;
        if (!(std::abs(h)<=8. && h==grid(h) && h*s==d.l[i])) return Code::unsupported;
        double change=h-offset[j]+offset[k];
        int from=root[j], to=root[k];
        if (from==to) return change==0. ? Code::ok : Code::inconsistent;
        auto& m=history[merges++];
        m.row=i; m.pivot=s; m.n=0;
        for (int v=0; v<d.n; ++v) if (root[v]==from) {
            m.index[m.n++]=v;
            offset[v]+=change;
            if (!(std::abs(offset[v])<=8.)) return Code::relation;
            root[v]=to;
        }
        return Code::ok;
    }

    Code append(const Problem& d, int i) {
        double v[max_n]{}, bias=0.;
        const auto& a=d.rows[i];
        for (int k=0; k<a.size; ++k) {
            int j=a.col[k];
            double w=a.val[k]*scale[j];
            bias+=w*offset[j];
            v[index[j]]+=w;
        }
        double norm=0.;
        for (int j=0; j<small.n; ++j) norm=std::max(norm,std::abs(v[j]));
        if (!(norm>0. && std::isfinite(norm))) return Code::projection;
        auto& b=small.rows[small.m];
        b.size=0;
        for (int j=0; j<small.n; ++j) if (v[j]!=0.) {
            if (b.size==terms) return Code::projection;
            b.col[b.size]=j;
            b.val[b.size++]=v[j]/norm;
        }
        double lo=(d.l[i]-bias)/norm, hi=(d.u[i]-bias)/norm;
        if (!(lo<hi && std::isfinite(lo) && std::isfinite(hi))) return Code::projection;
        small.l[small.m]=lo; small.u[small.m]=hi;
        source[small.m]=i; divisor[small.m]=norm;
        ++small.m;
        return Code::ok;
    }

    bool lift(const Problem& d, const double* z, double* x) const {
        for (int j=0; j<d.n; ++j) {
            double v=grid(z[index[j]]);
            if (!(std::abs(v)<=16.)) return false;
            x[j]=scale[j]*(v+offset[j]);
        }
        return true;
    }

    bool witness(const Problem& d) {
        for (int j=0; j<small.n; ++j) anchor[j]=.5*(small.l[j]+small.u[j]);
        for (passes=1; passes<=128; ++passes) {
            for (int i=0; i<small.m; ++i) {
                const auto& a=small.rows[i];
                double lo=small.l[i], hi=small.u[i], gap=(hi-lo)/256.;
                double v=a.dot(anchor), target=std::clamp(v,lo+gap,hi-gap);
                if (target==v) continue;
                double norm=0.;
                for (int j=0; j<a.size; ++j) norm+=a.val[j]*a.val[j];
                a.add((target-v)/norm,anchor);
            }
            bool strict=true;
            for (int i=0; i<small.m; ++i) {
                double v=small.rows[i].dot(anchor);
                strict &= small.l[i]<v && v<small.u[i];
            }
            if (!strict || !lift(d,anchor,center)) continue;
            for (int i=0; i<d.m; ++i) {
                double v=d.rows[i].dot(center);
                strict &= d.l[i]==d.u[i] ? v==d.l[i] : d.l[i]<v && v<d.u[i];
            }
            if (strict) return true;
        }
        passes=128;
        return false;
    }

    // Original-unit floating-point screen; the separate rational auditor
    // recomputes everything, including the feasibility and curvature proofs.
    bool check(const Problem& d, const double* x, const double* y) const {
        constexpr double tol=1.e-6;
        double at[max_n]{}, px[max_n], alpha=0., comp=0.;
        for (int i=0; i<d.m; ++i) {
            double v=d.rows[i].dot(x), lo=d.l[i], hi=d.u[i];
            if (lo==hi && v!=lo) return false;
            double a=std::max(lo-v,v-hi);
            if (!(a<=tol && std::abs(v-std::clamp(v+y[i],lo,hi))<=tol)) return false;
            if (a>0.) alpha=std::max(alpha,a/std::abs(v-d.rows[i].dot(center)));
            double h=y[i]*(v-(y[i]>=0. ? hi : lo));
            if (!(std::abs(h)<=tol*(1.+std::abs(y[i])) && std::isfinite(y[i]))) return false;
            comp+=h;
            d.rows[i].add(y[i],at);
        }
        d.product(x,px);
        double f=0., r2=0.;
        for (int i=0; i<d.n; ++i) {
            double r=px[i]+d.q[i]+at[i];
            if (!(std::abs(r)<=tol*(1.+std::max({std::abs(px[i]),std::abs(d.q[i]),
                                                std::abs(at[i])})))) return false;
            r2+=(scale[i]*r)*(scale[i]*r);
            f+=x[i]*(.5*px[i]+d.q[i]);
        }
        double lower=f+comp-r2/(2.*mu), upper=f;
        if (alpha>0.) {
            double h[max_n];
            for (int i=0; i<d.n; ++i) h[i]=x[i]+alpha*(center[i]-x[i]);
            d.product(h,px);
            upper=0.;
            for (int i=0; i<d.n; ++i) upper+=h[i]*(.5*px[i]+d.q[i]);
        }
        return std::isfinite(lower) && std::isfinite(upper) &&
               std::abs(upper-lower)<=tol*(1.+std::max(std::abs(upper),std::abs(lower)));
    }

public:
    Problem small;
    double center[max_n], scale[max_n], anchor[max_n], mu=0.;
    int passes=0;
    bool ready=false, reduced_fallback=false;

    Code solve(const Problem& d, double* x, double* y) {
        ready=reduced_fallback=false; merges=passes=0;
        int exponent[max_n];
        for (int j=0; j<d.n; ++j) {
            double v=d.p[j*d.n+j];
            if (!(v>0. && std::isfinite(v) && std::isfinite(d.q[j]))) return Code::curvature;
            int e=std::ilogb(v);
            exponent[j]=-(e<0 ? (e-1)/2 : e/2);
            if (std::abs(exponent[j])>40) return Code::curvature;
            scale[j]=std::scalbn(1.,exponent[j]);
            root[j]=j; offset[j]=0.;
        }
        mu=margin(d,exponent);
        if (mu<0x1p-26) return Code::curvature;
        for (int i=0; i<d.m; ++i) {
            if (!(std::isfinite(d.l[i]) && std::isfinite(d.u[i]) && d.l[i]<=d.u[i]))
                return Code::domain;
            if (d.l[i]!=d.u[i]) continue;
            auto status=link(d,i);
            if (status!=Code::ok) return status;
        }
        small.n=0; small.m=0;
        for (int j=0; j<d.n; ++j) if (root[j]==j) index[j]=small.n++;
        for (int j=0; j<d.n; ++j) index[j]=index[root[j]];
        // Put one normalized box per surviving component first.
        for (int pass=0; pass<2; ++pass) for (int i=0; i<d.m; ++i) {
            bool representative=i<d.n && root[i]==i;
            if (representative!=(pass==0) || d.l[i]==d.u[i]) continue;
            auto code=append(d,i);
            if (code!=Code::ok) return code;
        }
        int n=small.n;
        cost=std::max(1.,.5/mu);
        std::fill_n(small.p,n*n,0.);
        std::fill_n(small.q,n,0.);
        for (int j=0; j<d.n; ++j) {
            small.q[index[j]]+=cost*scale[j]*d.q[j];
            for (int k=0; k<d.n; ++k) {
                double w=cost*scale[j]*d.p[k*d.n+j]*scale[k];
                if (index[j]>=index[k]) small.p[index[k]*n+index[j]]+=w;
                small.q[index[j]]+=w*offset[k];
            }
        }
        for (int j=0; j<n; ++j) for (int k=0; k<j; ++k)
            small.p[j*n+k]=small.p[k*n+j];
        int zero[max_n]{};
        if (margin(small,zero)<.25) return Code::curvature;
        if (!witness(d)) return Code::phase;
        ready=true;
        network::Solver solver;
        network::Trace trace;
        double z[max_n], v[max_m];
        if (!solver.solve(small,anchor,z,v,trace)) {
            reduced_fallback=true;
            // Stock does not need the absolute curvature threshold. Undo
            // only the global cost multiplier, then restore the dual scale.
            if (stock(small,z,v,1.e-12,cost) || !network::check(small,anchor,z,v))
                return Code::reduced;
        }
        if (!lift(d,z,x)) return Code::original;
        std::fill_n(y,d.m,0.);
        for (int i=0; i<small.m; ++i) y[source[i]]=v[i]/(cost*divisor[i]);
        double g[max_n];
        d.product(x,g);
        for (int j=0; j<d.n; ++j) g[j]+=d.q[j];
        for (int i=0; i<d.m; ++i) d.rows[i].add(y[i],g);
        for (int i=merges-1; i>=0; --i) {
            const auto& h=history[i];
            double s=0.;
            for (int k=0; k<h.n; ++k) {
                int j=h.index[k];
                s-=scale[j]*g[j];
            }
            y[h.row]=s/h.pivot;
            d.rows[h.row].add(y[h.row],g);
        }
        return check(d,x,y) ? Code::ok : Code::original;
    }
};

} // namespace quotient
