#include "controls.hpp"
#include "../../qp.hpp"
#include <hpipm_d_dense_qp.h>
#include <hpipm_d_dense_qp_sol.h>
#include <hpipm_d_dense_qp_ipm.h>
#include <osqp.h>
#include <numeric>
#include <stdexcept>

namespace network {
class Stock final: public Method {
    int call(Problem& d,double* x,double* y) override {
        // Both P and A change every frame. Stock has no matrix update API.
        xqp::Csr p,a;
        p.col.reserve(d.n*(d.n+1)/2); p.val.reserve(d.n*(d.n+1)/2);
        a.col.reserve(d.m*terms); a.val.reserve(d.m*terms);
        for (int i=0; i<d.n; ++i) {
            for (int j=0; j<=i; ++j) if (double v=d.p[j*d.n+i]) {
                p.col.push_back(j); p.val.push_back(v);
            }
            p.ptr.push_back(int(p.col.size()));
        }
        for (int i=0; i<d.m; ++i) {
            const Row& v=d.rows[i];
            a.col.insert(a.col.end(),v.col,v.col+v.size);
            a.val.insert(a.val.end(),v.val,v.val+v.size);
            a.ptr.push_back(int(a.col.size()));
        }
        xqp::Options opt;
        opt.abs_tol=opt.rel_tol=eps;
        opt.accelerate_cold=false;
        xqp::Solver s(std::move(p),std::move(a),opt);
        auto v=s.solve({d.q,d.q+d.n},{d.l,d.l+d.m},{d.u,d.u+d.m});
        if (v.status!=xqp::Status::solved) return 500+int(v.status);
        std::copy_n(v.x.data(),d.n,x);
        std::copy_n(v.y.data(),d.m,y);
        return 0;
    }
};

class Osqp final: public Method {
    static constexpr int np=max_n*(max_n+1)/2, na=max_m*terms;
    int pp[max_n+1], pi[np], ap[max_n+1], ai[na], slot[na];
    double h[np], a[na];
    int check, polish;
    OSQPSolver* s=nullptr;
public:
    Osqp(int interval,int polishing):check(interval),polish(polishing) {}
    ~Osqp() override { if (s) osqp_cleanup(s); }
    int call(Problem& d,double* x,double* y) override {
        if (!s) {
            int k=0;
            for (int j=0; j<d.n; ++j) {
                pp[j]=k;
                for (int i=0; i<=j; ++i) pi[k++]=i;
            }
            pp[d.n]=k;
            std::fill_n(ap,d.n+1,0);
            for (int i=0; i<d.m; ++i)
                for (int t=0; t<d.rows[i].size; ++t) ++ap[d.rows[i].col[t]+1];
            std::partial_sum(ap,ap+d.n+1,ap);
            int pos[max_n]; std::copy_n(ap,d.n,pos);
            k=0;
            for (int i=0; i<d.m; ++i) for (int t=0; t<d.rows[i].size; ++t) {
                int j=pos[d.rows[i].col[t]]++;
                ai[j]=i;
                slot[k++]=j;
            }
        }
        for (int j=0; j<d.n; ++j) std::copy_n(d.p+j*d.n,j+1,h+pp[j]);
        int k=0;
        for (int i=0; i<d.m; ++i)
            for (int t=0; t<d.rows[i].size; ++t) a[slot[k++]]=d.rows[i].val[t];
        if (!s) {
            OSQPCscMatrix P{d.n,d.n,pp,pi,h,pp[d.n],-1,0};
            OSQPCscMatrix A{d.m,d.n,ap,ai,a,ap[d.n],-1,0};
            OSQPSettings opt;
            osqp_set_default_settings(&opt);
            opt.verbose=0; opt.eps_abs=opt.eps_rel=eps;
            opt.warm_starting=1; opt.polishing=polish;
            opt.check_termination=check; opt.max_iter=4000;
            if (osqp_setup(&s,&P,d.q,&A,d.l,d.u,d.m,d.n,&opt))
                throw std::runtime_error("OSQP setup");
        } else {
            if (osqp_update_data_vec(s,d.q,d.l,d.u) ||
                osqp_update_data_mat(s,h,nullptr,pp[d.n],a,nullptr,ap[d.n]))
                throw std::runtime_error("OSQP refresh");
        }
        if (int err=osqp_solve(s)) return 200+err;
        if (s->info->status_val!=OSQP_SOLVED) return 300+s->info->status_val;
        std::copy_n(s->solution->x,d.n,x);
        std::copy_n(s->solution->y,d.m,y);
        return 0;
    }
};

class Dense final: public Method {
    d_dense_qp_dim dim;
    d_dense_qp qp;
    d_dense_qp_sol sol;
    d_dense_qp_ipm_arg arg;
    d_dense_qp_ipm_ws ws;
    std::unique_ptr<char[]> block[5];
    bool first=true;
    void* storage(int i,size_t bytes) {
        block[i].reset(new char[std::max<size_t>(1,bytes)]);
        return block[i].get();
    }
public:
    Dense(int n,int m,hpipm_mode mode,double comp) {
        d_dense_qp_dim_create(&dim,storage(0,d_dense_qp_dim_memsize()));
        d_dense_qp_dim_set_all(n,0,n,m-n,0,&dim);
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
        int idx[max_n]; std::iota(idx,idx+n,0);
        d_dense_qp_set_idxb(idx,&qp);
    }
    int call(Problem& d,double* x,double* y) override {
        double a[max_n*max_m];
        dense(d,d.n,a);
        d_dense_qp_set_H(d.p,&qp);
        d_dense_qp_set_C(a,&qp);
        d_dense_qp_set_g(d.q,&qp);
        d_dense_qp_set_lb(d.l,&qp); d_dense_qp_set_ub(d.u,&qp);
        d_dense_qp_set_lg(d.l+d.n,&qp); d_dense_qp_set_ug(d.u+d.n,&qp);
        int warm=first ? 0 : 2;
        d_dense_qp_ipm_arg_set_warm_start(&warm,&arg);
        first=false;
        d_dense_qp_ipm_solve(&qp,&sol,&arg,&ws);
        int status; d_dense_qp_ipm_get_status(&ws,&status);
        if (status!=SUCCESS) return 400+status;
        double lo[max_m];
        d_dense_qp_sol_get_v(&sol,x);
        d_dense_qp_sol_get_lam_lb(&sol,lo);
        d_dense_qp_sol_get_lam_lg(&sol,lo+d.n);
        d_dense_qp_sol_get_lam_ub(&sol,y);
        d_dense_qp_sol_get_lam_ug(&sol,y+d.n);
        for (int i=0; i<d.m; ++i) y[i]-=lo[i];
        return 0;
    }
};
std::unique_ptr<Method> control(int k,int n,int m) {
    switch (k) {
        case 0: return std::make_unique<Stock>();
        case 1: return std::make_unique<Osqp>(5,0);
        case 2: return std::make_unique<Osqp>(25,0);
        case 3: return std::make_unique<Osqp>(1,1);
        case 4: return std::make_unique<Osqp>(5,1);
        case 5: return std::make_unique<Osqp>(10,1);
        case 6: return std::make_unique<Osqp>(25,1);
        case 7: return make_prox(n,m);
        case 8: return std::make_unique<Dense>(n,m,SPEED,eps);
        case 9: return std::make_unique<Dense>(n,m,SPEED,1.e-12);
        case 10: return std::make_unique<Dense>(n,m,BALANCE,1.e-12);
        default: throw std::invalid_argument("unknown control");
    }
}
} // namespace network
