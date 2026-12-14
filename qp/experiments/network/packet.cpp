#include "network.hpp"
#include "controls.hpp"
#include <chrono>
#include <cstdint>
#include <cstring>
#include <vector>

namespace network {
struct Input { Problem d; double anchor[max_n]; };

// Common input creation, never creates a solver or conversion pattern.
static bool read(Input& a, const double*& in, int n, int m, const Problem* prev) {
    auto& d=a.d;
    d.n=n; d.m=m;
    auto take=[&](double* out,int k) { std::copy_n(in,k,out); in+=k; };
    take(d.p,n*n); take(d.q,n); take(d.l,m); take(d.u,m); take(a.anchor,n);
    for (int i=0; i<m; ++i) {
        auto& r=d.rows[i];
        if (!(in[0]>=1 && in[0]<=terms && in[0]==std::trunc(in[0]))) return false;
        r.size=int(*in++);
        if (prev && r.size!=prev->rows[i].size) return false;
        for (int j=0; j<r.size; ++j) {
            if (!(in[2*j]>=0 && in[2*j]<n && in[2*j]==std::trunc(in[2*j]))) return false;
            r.col[j]=int(in[2*j]);
            r.val[j]=in[2*j+1];
            if ((j && r.col[j]<=r.col[j-1]) || r.val[j]==0.) return false;
            if (prev && r.col[j]!=prev->rows[i].col[j]) return false;
        }
        in+=2*terms;
        if (i<n && !(r.size==1 && r.col[0]==i && r.val[0]==1.)) return false;
    }
    return true;
}

extern "C" int network_packet(int method,int count,int n,int m,const double* input,
                              double* xy,std::int64_t* stats,int timed) noexcept {
    if (method<0 || method>11 || count<1 || count>24 ||
        n<1 || n>max_n || m<=n || m>max_m) return -1;
    try {
        using Clock=std::chrono::steady_clock;
        std::vector<Input> frames(count);
        for (int i=0; i<count; ++i)
            if (!read(frames[i],input,n,m,i ? &frames[0].d : nullptr)) return -2;
        const auto original=frames;
        std::unique_ptr<Method> base;
        std::unique_ptr<Solver> solver;
        for (int i=0; i<count; ++i) {
            auto& d=frames[i].d;
            double* a=frames[i].anchor;
            double* x=xy+i*(n+m);
            double* y=x+n;
            int status=0;
            bool fallback=false;
            Trace t;
            auto start=timed ? Clock::now() : Clock::time_point{};
            if (method==11) {
                if (!solver) solver=std::make_unique<Solver>();
                fallback=!solver->solve(d,a,x,y,t);
                if (i+1==count) solver.reset();
            }
            if (method!=11 || fallback) {
                if (!base) base=control(fallback ? 0 : method,n,m);
                status=base->call(d,x,y);
                if (fallback || i+1==count) base.reset();
                if (!status && !check(d,a,x,y)) status=-100;
            }
            auto finish=timed ? Clock::now() : Clock::time_point{};
            stats[6*i]=std::chrono::duration_cast<std::chrono::nanoseconds>(finish-start).count();
            stats[6*i+1]=status;
            stats[6*i+2]=fallback;
            stats[6*i+3]=t.proposals;
            stats[6*i+4]=t.eliminated;
            stats[6*i+5]=t.residual_rows;
        }
        return std::memcmp(original.data(),frames.data(),count*sizeof(Input)) ? -3 : 0;
    } catch (...) { return -4; }
}
} // namespace network
