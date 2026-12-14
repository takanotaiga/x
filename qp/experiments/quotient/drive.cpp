#include "quotient.hpp"
#include "../../qp.hpp"
#include <algorithm>
#include <memory>

using network::Problem;

// Each input is a cold call. No anchor or expected solution argument.
extern "C" int compare(int n, int m, const double* p, const double* q, const double* a,
                       const double* l, const double* u, double* xy, double* proof,
                       int* codes) noexcept {
    if (n<=0 || n>network::max_n || m<n || m>network::max_m) return -1;
    try {
        Problem d;
        d.n=n; d.m=m;
        std::copy_n(p,n*n,d.p); std::copy_n(q,n,d.q);
        std::copy_n(l,m,d.l); std::copy_n(u,m,d.u);
        bool equality=false;
        for (int i=0; i<m; ++i) {
            auto& r=d.rows[i];
            r.size=0;
            for (int j=0; j<n; ++j) if (double v=a[i*n+j]) {
                if (!std::isfinite(v) || r.size>=network::terms) return -2;
                r.col[r.size]=j; r.val[r.size++]=v;
            }
            if (r.size==0 || (i<n && !(r.size==1 && r.col[0]==i && r.val[0]==1.)))
                return -3;
            equality |= d.l[i]==d.u[i];
        }
        quotient::Cold c{};
        codes[0]=int(c.solve(d,xy,xy+n));
        codes[1]=c.ready;
        codes[2]=c.passes;
        proof[0]=c.mu;
        std::copy_n(c.scale,n,proof+1);
        if (c.ready) std::copy_n(c.center,n,proof+1+n);
        double* raw=xy+n+m;
        double maxt=*std::max_element(c.scale,c.scale+n);
        if (equality) codes[3]=2;
        else if (c.mu<.25*maxt*maxt) codes[3]=3;
        else if (!c.ready) codes[3]=4;
        else {
            network::Solver baseline;
            network::Trace t;
            codes[3]=baseline.solve(d,c.center,raw,raw+n,t) ? 0 : 1;
        }
        double* control=raw+n+m;
        codes[4]=quotient::stock(d,control,control+n,1.e-9);
        codes[5]=c.reduced_fallback;
        return 0;
    } catch (...) { return -4; }
}
