// Standalone one-shot native adapter for affine_gate.py. Uses owned copies
// for both calls, with equal construction/copy/destruction timing boundaries.
#include "affine.hpp"
#include <chrono>

struct Matrix {
    int rows;
    const int *ptr,*col;
    const double* val;
    xqp::Csr copy() const {
        int k=ptr[rows];
        return {{ptr,ptr+rows+1},{col,col+k},{val,val+k}};
    }
};

extern "C" int trial(Matrix pm,Matrix am,const double* q0,const double* l0,const double* u0,
                     int method,double tol,double* x,double* y,int* diagnostics,double* seconds) noexcept {
    using Clock=std::chrono::steady_clock;
    auto start=Clock::now();
    int code=-1;
    try {
        int n=pm.rows,m=am.rows;
        xqp::Csr p=pm.copy(),a=am.copy();
        xqp::Vec q(q0,q0+n),l(l0,l0+m),u(u0,u0+m);
        xqp::Options opts;
        opts.abs_tol=opts.rel_tol=tol;
        opts.accelerate_cold=method==1;
        xqp::affine::Report report;
        xqp::Result s;
        if (method==2) s=xqp::affine::solve(p,a,q,l,u,opts,&report);
        else s=xqp::Solver(std::move(p),std::move(a),opts).solve(q,l,u);
        if (s.x.size()!=size_t(n) || s.y.size()!=size_t(m)) return -2;
        std::copy(s.x.begin(),s.x.end(),x);
        std::copy(s.y.begin(),s.y.end(),y);
        diagnostics[0]=method==2?int(report.route):-1;
        diagnostics[1]=report.removed;
        diagnostics[2]=report.retained_rows;
        diagnostics[3]=s.factorizations;
        diagnostics[4]=s.split_steps;
        code=int(s.status);
    } catch (...) { code=-1; }
    *seconds=std::chrono::duration<double>(Clock::now()-start).count();
    return code;
}
