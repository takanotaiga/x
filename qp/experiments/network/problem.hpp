#pragma once
// Compact input contract. Finite disjoint arrays, 1 <= n <= max_n,
// n <= m <= max_m, P symmetric column-major >= I/4, rows contain
// 1..8 nonzeros in increasing index order, first n rows are identity.
#include <algorithm>
#include <cmath>

namespace network {
inline constexpr int max_n=96, max_m=3*max_n, terms=8;
struct Row {
    int size, col[terms];
    double val[terms];
    double dot(const double* x) const {
        double v=0.;
        for (int k=0; k<size; ++k) v+=val[k]*x[col[k]];
        return v;
    }
    void add(double a, double* v) const {
        for (int k=0; k<size; ++k) v[col[k]]+=a*val[k];
    }
};
struct Problem {
    int n,m;
    double p[max_n*max_n], q[max_n], l[max_m], u[max_m];
    Row rows[max_m];

    void product(const double* x, double* v) const {
        std::fill_n(v,n,0.);
        for (int j=0; j<n; ++j) if (x[j]!=0.)
            for (int i=0; i<n; ++i) v[i]+=p[j*n+i]*x[j];
    }
};

// Floating-point guard. The caller supplies a strict interior witness;
// this is not a proof of the curvature assumption or of exact feasibility.
inline bool check(const Problem& d, const double* center, const double* x, const double* y) {
    constexpr double tol=1.e-6;
    double at[max_n]{}, px[max_n], comp=0., alpha=0.;
    for (int i=0; i<d.m; ++i) {
        double z=d.rows[i].dot(x), a=d.rows[i].dot(center);
        double lo=d.l[i], hi=d.u[i];
        if (!(lo<a && a<hi) || !std::isfinite(y[i])) return false;
        double v=std::max(z-hi,lo-z);
        if (!(v<=tol && std::abs(z-std::clamp(z+y[i],lo,hi))<=tol)) return false;
        if (v>0.) alpha=std::max(alpha,v/std::abs(z-a));
        double c=y[i]*(z-(y[i]>=0. ? hi : lo));
        if (!(std::abs(c)<=tol*(1.+std::abs(y[i])))) return false;
        comp+=c;
        d.rows[i].add(y[i],at);
    }
    d.product(x,px);
    double f=0., r2=0.;
    for (int i=0; i<d.n; ++i) {
        double r=px[i]+d.q[i]+at[i];
        double scale=1.+std::max({std::abs(px[i]),std::abs(d.q[i]),std::abs(at[i])});
        if (!(std::abs(r)<=tol*scale)) return false;
        r2+=r*r;
        f+=x[i]*(.5*px[i]+d.q[i]);
    }
    double lower=f+comp-2*r2, upper=f;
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
} // namespace network
