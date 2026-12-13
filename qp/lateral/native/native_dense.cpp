// Dense benchmark only. xqp remains independent of all reference libraries.
#include "native_api.hpp"
#include <algorithm>
#include <array>
#include <stdexcept>
#include <numeric>
#include <osqp.h>
#include <hpipm_d_dense_qp.h>
#include <hpipm_d_dense_qp_sol.h>
#include <hpipm_d_dense_qp_ipm.h>
extern "C" void* create(const double*,const double*,double,int) noexcept;
extern "C" int solve(void*,const double*,const double*,const double*,double*,double*) noexcept;
extern "C" void release(void*) noexcept;

namespace native {
class Stock final: public Method {
    void* handle=nullptr;
    Problem* data=nullptr;
    void prepare(Problem& a, bool changed, bool warm) override {
        if(!handle || changed || !warm) {
            if(handle) release(handle);
            handle=create(a.p,a.a,eps,0);
            if(!handle) throw std::runtime_error("xqp setup");
        }
        data=&a;
    }
    int solve(double* x, double* y) override {
        return ::solve(handle,data->q,data->l,data->u,x,y);
    }
public:
    ~Stock() override { if(handle) release(handle); }
};

struct Pattern {
    static constexpr int NP=N*(N+1)/2, NA=3*N-1;
    int pp[N+1], pi[NP], ap[N+1], ai[NA];
    Pattern() {
        int ip=0, ia=0;
        for(int j=0;j<N;++j) {
            pp[j]=ip; ap[j]=ia;
            for(int i=0;i<=j;++i) pi[ip++]=i;
            ai[ia++]=j; ai[ia++]=N+j;
            if(j+1<N) ai[ia++]=N+j+1;
        }
        pp[N]=ip; ap[N]=ia;
    }
};
static Pattern pattern; // shape only
class Osqp final: public Method {
    int check, polish;
    OSQPSolver* s=nullptr;
    void prepare(Problem& a, bool changed, bool warm) override {
        double hv[Pattern::NP], av[Pattern::NA];
        if(!s || changed)
            for(int j=0;j<N;++j) std::copy_n(a.p+j*N,j+1,hv+pattern.pp[j]);
        if(!s) {
            for(int j=0;j<N;++j) for(int k=pattern.ap[j];k<pattern.ap[j+1];++k)
                av[k]=a.a[j*M+pattern.ai[k]];
            OSQPCscMatrix P{N,N,pattern.pp,pattern.pi,hv,Pattern::NP,-1,0};
            OSQPCscMatrix A{M,N,pattern.ap,pattern.ai,av,Pattern::NA,-1,0};
            OSQPSettings opt;
            osqp_set_default_settings(&opt);
            opt.verbose=0;
            opt.eps_abs=opt.eps_rel=eps;
            opt.warm_starting=1;
            opt.polishing=polish;
            opt.check_termination=check;
            opt.max_iter=4000;
            if(osqp_setup(&s,&P,a.q,&A,a.l,a.u,M,N,&opt)) throw std::runtime_error("OSQP setup");
        } else {
            if(osqp_update_data_vec(s,a.q,a.l,a.u)) throw std::runtime_error("OSQP q/l/u");
            if(changed && osqp_update_data_mat(s,hv,nullptr,Pattern::NP,nullptr,nullptr,0))
                throw std::runtime_error("OSQP P");
            if(!warm) osqp_cold_start(s);
        }
    }
    int solve(double* x, double* y) override {
        if(int err=osqp_solve(s)) return 200+err;
        if(s->info->status_val!=OSQP_SOLVED) return 300+s->info->status_val;
        std::copy_n(s->solution->x,N,x); std::copy_n(s->solution->y,M,y);
        return 0;
    }
public:
    Osqp(int c, int p):check(c),polish(p){}
    ~Osqp() override { if(s) osqp_cleanup(s); }
};

// Use native box bounds for I and general rows for D. HPIPM owns its packed data.
class Dense final: public Method {
    d_dense_qp_dim dim;
    d_dense_qp qp;
    d_dense_qp_sol sol;
    d_dense_qp_ipm_arg arg;
    d_dense_qp_ipm_ws ws;
    std::unique_ptr<char[]> block[5];
    bool first=true;
    void* storage(int i, size_t bytes) {
        block[i].reset(new char[std::max<size_t>(1,bytes)]);
        return block[i].get();
    }
    void prepare(Problem& a, bool changed, bool warm) override {
        if(first) {
            int idx[N]; std::iota(idx,idx+N,0);
            double D[N*N];
            for(int j=0;j<N;++j) std::copy_n(a.a+j*M+N,N,D+j*N);
            d_dense_qp_set_idxb(idx,&qp);
            d_dense_qp_set_C(D,&qp);
        }
        if(first || changed) d_dense_qp_set_H(a.p,&qp);
        d_dense_qp_set_g(a.q,&qp);
        d_dense_qp_set_lb(a.l,&qp); d_dense_qp_set_ub(a.u,&qp);
        d_dense_qp_set_lg(a.l+N,&qp); d_dense_qp_set_ug(a.u+N,&qp);
        int w=warm && !first ? 2:0;
        d_dense_qp_ipm_arg_set_warm_start(&w,&arg);
        first=false;
    }
    int solve(double* x, double* y) override {
        d_dense_qp_ipm_solve(&qp,&sol,&arg,&ws);
        int status; d_dense_qp_ipm_get_status(&ws,&status);
        if(status!=SUCCESS) return 400+status;
        double lo[M];
        d_dense_qp_sol_get_v(&sol,x);
        d_dense_qp_sol_get_lam_lb(&sol,lo);
        d_dense_qp_sol_get_lam_lg(&sol,lo+N);
        d_dense_qp_sol_get_lam_ub(&sol,y);
        d_dense_qp_sol_get_lam_ug(&sol,y+N);
        for(int i=0;i<M;++i) y[i]-=lo[i];
        return 0;
    }
public:
    Dense(hpipm_mode mode, double comp) {
        d_dense_qp_dim_create(&dim,storage(0,d_dense_qp_dim_memsize()));
        d_dense_qp_dim_set_all(N,0,N,N,0,&dim);
        d_dense_qp_create(&dim,&qp,storage(1,d_dense_qp_memsize(&dim)));
        d_dense_qp_sol_create(&dim,&sol,storage(2,d_dense_qp_sol_memsize(&dim)));
        d_dense_qp_ipm_arg_create(&dim,&arg,storage(3,d_dense_qp_ipm_arg_memsize(&dim)));
        d_dense_qp_ipm_arg_set_default(mode,&arg);
        double tol=eps; int it=80;
        d_dense_qp_ipm_arg_set_iter_max(&it,&arg);
        d_dense_qp_ipm_arg_set_tol_stat(&tol,&arg);
        d_dense_qp_ipm_arg_set_tol_eq(&tol,&arg);
        d_dense_qp_ipm_arg_set_tol_ineq(&tol,&arg);
        d_dense_qp_ipm_arg_set_tol_comp(&comp,&arg);
        d_dense_qp_ipm_ws_create(&dim,&arg,&ws,storage(4,d_dense_qp_ipm_ws_memsize(&dim,&arg)));
    }
};
std::unique_ptr<Method> make_dense(int method) {
    switch(method) {
        case 0: return std::make_unique<Stock>();
        case 1: return std::make_unique<Osqp>(5,0);
        case 2: return std::make_unique<Osqp>(25,0);
        case 3: return std::make_unique<Osqp>(1,1);
        case 4: return std::make_unique<Osqp>(5,1);
        case 5: return std::make_unique<Osqp>(10,1);
        case 6: return std::make_unique<Osqp>(25,1);
        case 7: return make_prox();
        case 8: return std::make_unique<Dense>(SPEED,eps);
        case 9: return std::make_unique<Dense>(SPEED,1e-12);
        case 10: return std::make_unique<Dense>(BALANCE,1e-12);
        default: throw std::invalid_argument("unsupported dense method");
    }
}
}
