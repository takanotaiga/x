#pragma once
// A conditional initializer for the unchanged Quotient implementation.
// Both the original failed search and any full retry are charged.
#include "../quotient/quotient.hpp"
#include <cstdint>

namespace graph_start {
using network::Problem;
using network::max_n;
using network::max_m;
using quotient::Code;

enum class Route { unchanged, unsupported, capacity, no_grid, witness,
                   retry, shifted, dual, recovered };

struct Trace {
    Code initial=Code::domain, retry=Code::domain;
    Route route=Route::unchanged;
    int first_passes=0, retry_passes=0, trials=0, sweeps=0, arcs=0;
    int first_stock=0, retry_stock=0, reserve=-1;
    bool certified=false;
    double max_extra=0.;
};

class Graph {
    using Int=std::int64_t;
    static constexpr int bits=40;
    static constexpr Int unit=Int(1)<<bits;
    struct Edge {
        int from,to;    // lo <= z[to]-z[from] <= hi on the lattice
        Int lo,hi;
        bool fixed;
        Int gap(int shift) const { return fixed || !shift || hi<=lo ? 0 : (hi-lo)>>shift; }
    } rows[max_m];

    // Every coefficient times its variable scale must be a power of
    // two in magnitude; the two terms of a pair must have opposite signs.
    bool convert(const Problem& d, const double* t) {
        for (int j=0; j<d.n; ++j)
            if (!(t[j]>=0x1p-40 && t[j]<=0x1p40 &&
                  t[j]==std::scalbn(1.,std::ilogb(t[j])))) return false;
        for (int i=0; i<d.m; ++i) {
            const auto& a=d.rows[i];
            if (a.size<1 || a.size>2) return false;
            int v=a.col[0], u=a.size==1 ? d.n : a.col[1];
            double c=a.val[0]*t[v], w=std::abs(c);
            if (!(w>=0x1p-80 && w<=0x1p80 &&
                  w==std::scalbn(1.,std::ilogb(w)) && c/t[v]==a.val[0])) return false;
            if (a.size==2 && !(a.val[1]*t[u]==-c && -c/t[u]==a.val[1])) return false;
            if (c<0.) std::swap(u,v);
            double lo=d.l[i]/w, hi=d.u[i]/w;
            if (!(lo>=-16. && hi<=16. && lo<=hi && lo*w==d.l[i] && hi*w==d.u[i]))
                return false;
            if (lo==hi) {
                if (std::trunc(lo*unit)!=lo*unit) return false;
                rows[i]={u,v,Int(lo*unit),Int(hi*unit),true};
            } else {
                // The greatest integer strictly below b is ceil(b)-1.
                rows[i]={u,v,Int(std::floor(lo*unit))+1,Int(std::ceil(hi*unit))-1,false};
            }
        }
        return true;
    }

    bool attempt(const Problem& d, const double* t, int shift, double* center, Trace& log) const {
        // All-zero sources; each round adds at most one arc. A path of
        // <=97 arcs each below 2^45 fits in int64 with ample headroom.
        Int dist[max_n+1]{}, next[max_n+1];
        ++log.trials;
        for (int pass=0; pass<=d.n; ++pass) {
            ++log.sweeps;
            std::copy_n(dist,d.n+1,next);
            bool changed=false;
            for (int i=0; i<d.m; ++i) {
                const auto& e=rows[i];
                Int gap=e.gap(shift);
                Int upper=dist[e.from]+e.hi-gap;
                Int lower=dist[e.to]-e.lo-gap;
                if (upper<next[e.to]) { next[e.to]=upper; changed=true; }
                if (lower<next[e.from]) { next[e.from]=lower; changed=true; }
                log.arcs+=2;
            }
            if (!changed) {
                // Independently test every edge against the original
                // strict lattice intervals, not just the final updates.
                for (int i=0; i<d.m; ++i) {
                    const auto& e=rows[i];
                    Int diff=dist[e.to]-dist[e.from];
                    if (diff<e.lo || diff>e.hi) return false;
                }
                for (int i=0; i<d.n; ++i) {
                    Int z=dist[i]-dist[d.n];
                    if (z < -16*unit || z > 16*unit) return false;
                    center[i]=t[i]*(double(z)/unit);
                }
                log.reserve=shift;
                return true;
            }
            std::copy_n(next,d.n+1,dist);
        }
        return false;
    }

public:
    Route initialize(const Problem& d, const double* t, double* center, Trace& log) {
        log.certified=false;
        if (!convert(d,t)) return Route::unsupported;
        if (d.m+d.n>max_m) return Route::capacity;
        // Try a comfortable relative margin for the inset projection.
        // A negative cycle only rejects this tightened grid problem.
        for (int shift:{5,7,0}) if (attempt(d,t,shift,center,log)) {
            for (int i=0; i<d.m; ++i) {
                double a=d.rows[i].dot(center);
                if (d.l[i]==d.u[i] ? a!=d.l[i] : !(d.l[i]<a && a<d.u[i]))
                    return Route::witness;
            }
            log.certified=true;
            return Route::recovered;
        }
        return Route::no_grid;
    }
};

class Solver {
    // A synthetic multiplier can be moved to the identical original
    // coordinate row. Complementarity can change: check from scratch.
    bool recheck(const Problem& d, const double* x, const double* y) const {
        using Real=long double;
        constexpr Real tol=1.e-6L;
        Real at[max_n]{}, alpha=0., comp=0.;
        for (int i=0; i<d.m; ++i) {
            const auto& row=d.rows[i];
            Real z=0., c=0., v=y[i], lo=d.l[i], hi=d.u[i];
            for (int k=0; k<row.size; ++k) {
                int j=row.col[k];
                Real a=row.val[k];
                z+=a*x[j]; c+=a*center[j]; at[j]+=a*v;
            }
            if (lo==hi ? (z!=lo || c!=lo) : !(lo<c && c<hi)) return false;
            Real error=std::max(lo-z,z-hi);
            if (!(error<=tol && std::abs(z-std::clamp(z+v,lo,hi))<=tol)) return false;
            if (error>0.) alpha=std::max(alpha,error/std::abs(z-c));
            Real h=v*(z-(v>=0. ? hi : lo));
            if (!(std::isfinite(v) && std::abs(h)<=tol*(1.+std::abs(v)))) return false;
            comp+=h;
        }
        Real f=0., r2=0., upper=0., h[max_n];
        for (int i=0; i<d.n; ++i) h[i]=(1.-alpha)*x[i]+alpha*center[i];
        for (int i=0; i<d.n; ++i) {
            Real px=0., ph=0., q=d.q[i];
            for (int j=0; j<d.n; ++j) {
                Real p=d.p[i*d.n+j];
                px+=p*x[j]; ph+=p*h[j];
            }
            Real r=px+q+at[i];
            if (!(std::abs(r)<=tol*(1.+std::max({std::abs(px),std::abs(q),
                                                  std::abs(at[i])})))) return false;
            r2+=(r*scale[i])*(r*scale[i]);
            f+=x[i]*(.5L*px+q);
            upper+=h[i]*(.5L*ph+q);
        }
        Real lower=f+comp-r2/(2.*mu);
        return std::isfinite(lower) && std::isfinite(upper) &&
               std::abs(upper-lower)<=tol*(1.+std::max(std::abs(upper),std::abs(lower)));
    }

public:
    // Proof data for the independent verifier. center is meaningful only
    // after success or a certified graph initialization.
    double mu=0., scale[max_n]{}, center[max_n]{};
    bool solve(const Problem& d, double* x, double* y, Trace& log) {
        log={};
        quotient::Cold cold{};
        log.initial=cold.solve(d,x,y);
        log.first_passes=cold.passes;
        log.first_stock=cold.reduced_fallback;
        mu=cold.mu;
        std::copy_n(cold.scale,d.n,scale);
        if (log.initial==Code::ok) {
            std::copy_n(cold.center,d.n,center);
            return true;
        }
        if (log.initial!=Code::phase) return false;
        Graph graph;
        log.route=graph.initialize(d,scale,center,log);
        if (log.route!=Route::recovered) return false;

        // Quotient starts at the midpoint of its leading box bounds.
        // Enclose all actual boxes strictly; retain ALL original rows.
        Problem aug{};
        aug.n=d.n; aug.m=d.n+d.m;
        std::copy_n(d.p,d.n*d.n,aug.p);
        std::copy_n(d.q,d.n,aug.q);
        for (int j=0; j<d.n; ++j) {
            aug.rows[j]={1,{j},{1.}};
            aug.l[j]=center[j]-64.*scale[j];
            aug.u[j]=center[j]+64.*scale[j];
            if (!(aug.l[j]<d.l[j] && d.u[j]<aug.u[j] &&
                  .5*(aug.l[j]+aug.u[j])==center[j])) {
                log.route=Route::witness;
                return false;
            }
        }
        for (int i=0; i<d.m; ++i) {
            aug.rows[d.n+i]=d.rows[i];
            aug.l[d.n+i]=d.l[i]; aug.u[d.n+i]=d.u[i];
        }
        double dual[max_m];
        log.retry=cold.solve(aug,x,dual);
        log.retry_passes=cold.passes;
        log.retry_stock=cold.reduced_fallback;
        if (log.retry!=Code::ok) { log.route=Route::retry; return false; }
        for (int i=0; i<d.n; ++i) {
            if (cold.center[i]!=center[i]) { log.route=Route::shifted; return false; }
            if (!(aug.l[i]<x[i] && x[i]<aug.u[i]) || !std::isfinite(dual[i])) {
                log.route=Route::dual; return false;
            }
            log.max_extra=std::max(log.max_extra,std::abs(dual[i]));
        }
        if (log.max_extra>1.e-12) { log.route=Route::dual; return false; }
        for (int i=0; i<d.n; ++i) {
            dual[d.n+i]+=dual[i];
            dual[i]=0.;
        }
        std::copy_n(dual+d.n,d.m,y);
        if (!recheck(d,x,y)) { log.route=Route::dual; return false; }
        return true;
    }
};

} // namespace graph_start
