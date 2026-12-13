// Thin ProxSuite dense C++ adapter. EQUALITY_CONSTRAINED_INITIAL_GUESS
// is the default restart; no previous iterate in the reset comparison.
#include "native_api.hpp"
#include <proxsuite/proxqp/dense/dense.hpp>
namespace native {
namespace ps=proxsuite::proxqp;
class Prox final: public Method {
    ps::dense::QP<double> s{N,0,M};
    bool first=true;
    void prepare(Problem& a, bool changed, bool warm) override {
        using Eigen::Map;
        Map<const Eigen::MatrixXd> H(a.p,N,N), C(a.a,M,N);
        Map<const Eigen::VectorXd> g(a.q,N), l(a.l,M), u(a.u,M);
        if(first) {
            first=false;
            s.settings.eps_abs=s.settings.eps_rel=eps;
            s.settings.verbose=false;
            s.init(H,g,proxsuite::nullopt,proxsuite::nullopt,C,l,u);
        } else {
            s.settings.initial_guess=warm ? ps::InitialGuessStatus::WARM_START_WITH_PREVIOUS_RESULT
                                          : ps::InitialGuessStatus::EQUALITY_CONSTRAINED_INITIAL_GUESS;
            if(changed) s.update(H,g,proxsuite::nullopt,proxsuite::nullopt,proxsuite::nullopt,l,u);
            else s.update(proxsuite::nullopt,g,proxsuite::nullopt,proxsuite::nullopt,proxsuite::nullopt,l,u);
        }
    }
    int solve(double* x, double* y) override {
        s.solve();
        if(s.results.info.status!=ps::QPSolverOutput::PROXQP_SOLVED) return 100+int(s.results.info.status);
        std::copy_n(s.results.x.data(),N,x);
        std::copy_n(s.results.z.data(),M,y);
        return 0;
    }
};
std::unique_ptr<Method> make_prox() {return std::make_unique<Prox>();}
}
