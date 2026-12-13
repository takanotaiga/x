// Scope 0: original dense matrices. Scope 1: same five-state Horizon for all
// methods. The packet boundary and independent auditors are outside all timers.
#include "native_api.hpp"
#include "lateral_stage.hpp"
#include <hpipm_d_ocp_qp.h>
#include <hpipm_d_ocp_qp_sol.h>
#include <hpipm_d_ocp_qp_ipm.h>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace native {
using lateral::Horizon;
std::unique_ptr<Method> make_dense(int method);
class StageSolver {
    d_ocp_qp_dim dim;
    d_ocp_qp qp;
    d_ocp_qp_sol sol;
    d_ocp_qp_ipm_arg arg;
    d_ocp_qp_ipm_ws ws;
    std::unique_ptr<char[]> block[5];
    bool first=true;
    void* storage(int i, size_t bytes) {
        block[i].reset(new char[std::max<size_t>(1,bytes)]);
        return block[i].get();
    }
public:
    explicit StageSolver(int method) {
        int nx[N+1], nu[N+1], zero[N+1]={};
        for(int i=0;i<=N;++i) { nx[i]=i?5:0; nu[i]=i==N?0:1; }
        d_ocp_qp_dim_create(N,&dim,storage(0,d_ocp_qp_dim_memsize(N)));
        d_ocp_qp_dim_set_all(nx,nu,zero,nu,nu,zero,&dim);
        d_ocp_qp_create(&dim,&qp,storage(1,d_ocp_qp_memsize(&dim)));
        d_ocp_qp_sol_create(&dim,&sol,storage(2,d_ocp_qp_sol_memsize(&dim)));
        d_ocp_qp_ipm_arg_create(&dim,&arg,storage(3,d_ocp_qp_ipm_arg_memsize(&dim)));
        d_ocp_qp_ipm_arg_set_default(method==13 ? BALANCE:SPEED,&arg);
        double tol=eps, comp=method==11?eps:1.e-12;
        int it=80, classical=0;
        d_ocp_qp_ipm_arg_set_iter_max(&it,&arg);
        d_ocp_qp_ipm_arg_set_tol_stat(&tol,&arg);
        d_ocp_qp_ipm_arg_set_tol_eq(&tol,&arg);
        d_ocp_qp_ipm_arg_set_tol_ineq(&tol,&arg);
        d_ocp_qp_ipm_arg_set_tol_comp(&comp,&arg);
        // The stage Hessians are only semidefinite. Classical recursion
        // requires positivity of the reduced Hessian, proved by the audit.
        d_ocp_qp_ipm_arg_set_ric_alg(&classical,&arg);
        d_ocp_qp_ipm_ws_create(&dim,&arg, &ws,storage(4,d_ocp_qp_ipm_ws_memsize(&dim,&arg)));
    }
    void prepare(Horizon& h, bool warm) {
        int zero=0;
        for(int i=0;i<=N;++i) {
            auto& t=h.s[i];
            if(i>0) {
                d_ocp_qp_set_Q(i,t.Q,&qp);
                d_ocp_qp_set_q(i,t.q,&qp);
            }
            if(i==N) break;
            if(i>0) {
                d_ocp_qp_set_A(i,t.A,&qp);
                d_ocp_qp_set_S(i,t.S,&qp);
                d_ocp_qp_set_C(i,t.C,&qp);
            }
            d_ocp_qp_set_B(i,t.B,&qp);
            d_ocp_qp_set_b(i,t.b,&qp);
            d_ocp_qp_set_R(i,&t.R,&qp);
            d_ocp_qp_set_r(i,&t.r,&qp);
            d_ocp_qp_set_D(i,&t.D,&qp);
            if(first) d_ocp_qp_set_idxbu(i,&zero,&qp);
            d_ocp_qp_set_lbu(i,&t.lbu,&qp);
            d_ocp_qp_set_ubu(i,&t.ubu,&qp);
            d_ocp_qp_set_lg(i,&t.lg,&qp);
            d_ocp_qp_set_ug(i,&t.ug,&qp);
        }
        int w=warm && !first ? 2:0;
        d_ocp_qp_ipm_arg_set_warm_start(&w,&arg);
        first=false;
    }
    int solve(double* x, double* y) {
        d_ocp_qp_ipm_solve(&qp,&sol,&arg,&ws);
        int status; d_ocp_qp_ipm_get_status(&ws,&status);
        if(status!=SUCCESS) return 500+status;
        double lb[N],ub[N],lg[N],ug[N];
        for(int i=0;i<N;++i) {
            d_ocp_qp_sol_get_u(i,&sol,&x[i]);
            d_ocp_qp_sol_get_lam_lb(i,&sol,&lb[i]);
            d_ocp_qp_sol_get_lam_ub(i,&sol,&ub[i]);
            d_ocp_qp_sol_get_lam_lg(i,&sol,&lg[i]);
            d_ocp_qp_sol_get_lam_ug(i,&sol,&ug[i]);
        }
        lateral::signed_duals(lb,ub,lg,ug,y);
        return 0;
    }
};

using Clock=std::chrono::steady_clock;
static std::int64_t ns(Clock::duration d) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(d).count();
}
constexpr int WIDTH=N*N+N+M*N+M*2;
static_assert(sizeof(Problem)==sizeof(double)*WIDTH);
static_assert(std::is_trivially_copyable_v<Problem>);
static void load(Horizon& h, const double* z) {
    lateral::build(h,z,z+N,z+2*N,z+3*N,z[3*N+3],z[3*N+4]);
}
extern "C" int native_packet(int method, int lifecycle, int scope, int count,
                             const double* inputs, double* xy, std::int64_t* parts, int* codes) noexcept {
    if(method<0 || method>13 || scope<0 || scope>1 || lifecycle<0 || lifecycle>2 ||
       (method>=11 && !scope) || count<1 || count>40) return -1;
    try {
        // Preconstruct inputs only, never a solver or condensed data for scope 1.
        std::vector<Horizon> horizons(scope ? count:0);
        std::vector<Problem> dense(scope ? 0:count);
        if(scope) {
            for(int i=0;i<count;++i) load(horizons[i], inputs+i*(3*N+5));
        } else {
            std::memcpy(dense.data(),inputs,count*sizeof(Problem));
        }
        auto old_h=horizons; auto old_d=dense;
        std::unique_ptr<Method> solver;
        std::unique_ptr<StageSolver> ocp;
        Problem compact[2];
        for(int i=0;i<count;++i) {
            const bool use_stage=method>=11, warm=lifecycle==2 && i>0;
            double* x=xy+i*(N+M);
            double* y=x+N;
            const auto start=parts ? Clock::now():Clock::time_point{};
            if(use_stage) {
                if(!ocp) ocp=std::make_unique<StageSolver>(method);
                ocp->prepare(horizons[i],warm);
            } else {
                auto& data=scope?compact[i%2]:dense[i];
                if(scope) lateral::condense(horizons[i],data.p,data.q,data.a,data.l,data.u);
                bool changed=false;
                if(solver) {
                    const auto& prev=scope ? compact[1-i%2]:dense[i-1];
                    changed=std::memcmp(data.p,prev.p,sizeof(data.p))!=0;
                } else solver=make_dense(method);
                solver->prepare(data,changed,warm);
            }
            const auto mid=parts ? Clock::now():Clock::time_point{};
            codes[i]=use_stage? ocp->solve(x,y):solver->solve(x,y);
            if(!lifecycle || i+1==count) { solver.reset(); ocp.reset(); }
            if(!parts) continue;
            const auto stop=Clock::now();
            parts[2*i]=ns(mid-start); parts[2*i+1]=ns(stop-mid);
        }
        if(scope ? std::memcmp(old_h.data(),horizons.data(),count*sizeof(Horizon))
                 : std::memcmp(old_d.data(),dense.data(),count*sizeof(Problem))) return -2;
        return 0;
    } catch(...) {return -3;}
}
}
