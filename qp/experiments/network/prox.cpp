#include "controls.hpp"
#include <proxsuite/proxqp/dense/dense.hpp>

namespace network {
namespace ps=proxsuite::proxqp;
class Prox final: public Method {
    ps::dense::QP<double> s;
    double a[max_n*max_m];
    bool first=true;
public:
    Prox(int n,int m):s(n,0,m) {
        s.settings.eps_abs=s.settings.eps_rel=eps;
        s.settings.verbose=false;
    }
    int call(Problem& d,double* x,double* y) override {
        dense(d,0,a);
        using Eigen::Map;
        Map<const Eigen::MatrixXd> P(d.p,d.n,d.n), C(a,d.m,d.n);
        Map<const Eigen::VectorXd> q(d.q,d.n), l(d.l,d.m), u(d.u,d.m);
        if (first) {
            s.init(P,q,proxsuite::nullopt,proxsuite::nullopt,C,l,u);
            first=false;
        } else {
            s.settings.initial_guess=ps::InitialGuessStatus::WARM_START_WITH_PREVIOUS_RESULT;
            s.update(P,q,proxsuite::nullopt,proxsuite::nullopt,C,l,u);
        }
        s.solve();
        if (s.results.info.status!=ps::QPSolverOutput::PROXQP_SOLVED)
            return 100+int(s.results.info.status);
        std::copy_n(s.results.x.data(),d.n,x);
        std::copy_n(s.results.z.data(),d.m,y);
        return 0;
    }
};
std::unique_ptr<Method> make_prox(int n,int m) { return std::make_unique<Prox>(n,m); }
} // namespace network
