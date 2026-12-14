#include "graph.hpp"

extern "C" int graph_call(int n,int m,const double* p,const double* q,const double* a,
                          const double* l,const double* u,double* xy,double* proof,
                          int* result) noexcept {
    if (n<=0 || n>network::max_n || m<n || m>network::max_m) return -1;
    try {
        network::Problem d{};
        d.n=n; d.m=m;
        std::copy_n(p,n*n,d.p); std::copy_n(q,n,d.q);
        std::copy_n(l,m,d.l); std::copy_n(u,m,d.u);
        for (int i=0; i<m; ++i) {
            auto& r=d.rows[i];
            for (int j=0; j<n; ++j) if (double v=a[i*n+j]) {
                if (!std::isfinite(v) || r.size>=network::terms) return -2;
                r.col[r.size]=j; r.val[r.size++]=v;
            }
            if (r.size==0 || (i<n && !(r.size==1 && r.col[0]==i && r.val[0]==1.)))
                return -3;
        }
        graph_start::Solver solver;
        graph_start::Trace t;
        bool ok=solver.solve(d,xy,xy+n,t);
        int stats[]={ok,int(t.initial),int(t.retry),int(t.route),t.first_passes,t.retry_passes,
                     t.trials,t.sweeps,t.arcs,t.first_stock,t.retry_stock,t.reserve,t.certified};
        std::copy_n(stats,13,result);
        proof[0]=solver.mu; proof[2*n+1]=t.max_extra;
        std::copy_n(solver.scale,n,proof+1);
        if (ok || t.certified) std::copy_n(solver.center,n,proof+1+n);
        return 0;
    } catch (...) { return -4; }
}
