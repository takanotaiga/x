// Opt-in, strictly convex objective certificates. No default solver changes.
#pragma once
#include "../certified-box/objective.hpp"

namespace xqp::curvature {

enum class Decision { certified, no_curvature, no_solution, invalid_point,
                      infeasible_point, above_budget, arithmetic_limit };

struct Proof {
    double delta = 0.;
    // Row-major lower triangular L in units of 2^-21. Empty means L=0.
    std::vector<int> factor;
};

namespace impl {
using Z = objective::proof::D<288>;
using Gate = objective::proof::Gate<288>;
using Rows = std::vector<Vec>;
constexpr int limit = 64;
constexpr int max_entry = 1 << 22;
static_assert(std::int64_t(limit)*max_entry*max_entry <= (std::int64_t(1)<<53));

// Choose T_ii=2^s_i so each diagonal of B=TPT lies in [1,4).
inline Ids scales(const Csr& p) {
    if (p.ptr.size() < 2) throw std::invalid_argument("empty Hessian");
    p.validate(p.rows(),true);
    if (p.rows() > limit) return {};
    Ids shifts;
    for (int i = 0; i < p.rows(); ++i) {
        int k = p.ptr[i+1]-1;
        if (k < p.ptr[i] || p.col[k] != i || p.val[k] <= 0) return {};
        int e = std::ilogb(p.val[k]);
        shifts.push_back(-(e/2) + (e < 0 && e%2 != 0));
    }
    return shifts;
}

// The factor is never trusted. Prove B - delta I - L L' is symmetric
// diagonally dominant with nonnegative diagonal, hence PSD. Product sums
// fit in 50 magnitude bits plus a possible endpoint bit.
inline bool valid(const Csr& p, const Ids& shifts, const Proof& proof) {
    if (shifts.empty() || !(proof.delta > 0) || !std::isfinite(proof.delta)) return false;
    int n = p.rows();
    const auto& l = proof.factor;
    if (!l.empty()) {
        if (l.size() != size_t(n*n)) return false;
        for (int i = 0; i < n; ++i) for (int j = 0; j < n; ++j) {
            int v = l[i*n+j];
            if (v < -max_entry || v > max_entry || (j>i && v)) return false;
        }
    }
    try {
        std::vector<Z> margin(n,-Z(proof.delta));
        for (int i = 0; i < n; ++i) {
            int t = p.ptr[i];
            for (int j = 0; j <= i; ++j) {
                Z z;
                if (t < p.ptr[i+1] && p.col[t] == j) {
                    // Keep the two scales separate even if their product overflows.
                    z = Z(p.val[t++])*Z(std::ldexp(1.,shifts[i]))*Z(std::ldexp(1.,shifts[j]));
                }
                if (!l.empty()) {
                    std::int64_t dot = 0;
                    for (int k = 0; k <= j; ++k)
                        dot += std::int64_t(l[i*n+k]) * l[j*n+k];
                    z += -Z(double(dot)*0x1p-42);
                }
                if (i == j) {
                    margin[i] += z;
                } else {
                    if (z.sign() > 0) z = -z;
                    margin[i] += z;
                    margin[j] += z;
                }
            }
        }
        return std::all_of(margin.begin(),margin.end(),[](const Z& z){ return z.sign() >= 0; });
    } catch (objective::proof::TooWide&) { return false; }
}

inline Proof propose(const Csr& p, const Ids& shifts) {
    if (shifts.empty()) return {};
    const int n = p.rows();
    // First try without any factor. Otherwise reserve 2*delta on the
    // diagonal; one delta absorbs rounding, the other certifies curvature.
    Proof diagonal{0x1p-8,{}};
    if (valid(p,shifts,diagonal)) return diagonal;
    Rows b(n,Vec(n));
    for (int i = 0; i < n; ++i)
        for (int k = p.ptr[i]; k < p.ptr[i+1]; ++k) {
            int j = p.col[k];
            b[i][j] = std::ldexp(p.val[k],shifts[i]+shifts[j]);
        }
    for (int e = -2; e >= -22; e -= 2) {
        Proof proposal{std::ldexp(1.,e),Ids(n*n)};
        Rows l(n,Vec(n));
        bool ok = true;
        for (int i = 0; i < n && ok; ++i) {
            for (int j = 0; j <= i; ++j) {
                double v = b[i][j];
                for (int t = 0; t < j; ++t) v -= l[i][t]*l[j][t];
                if (i == j) {
                    v -= 2*proposal.delta;
                    if (!(v > 0)) { ok = false; break; }
                    v = std::sqrt(v);
                } else {
                    v /= l[j][j];
                }
                if (!std::isfinite(v) || std::abs(v) > 2.) { ok = false; break; }
                l[i][j] = v;
                proposal.factor[i*n+j] = int(std::round(v*0x1p21));
            }
        }
        if (ok && valid(p,shifts,proposal)) return proposal;
    }
    return {};
}

inline Decision check(const Gate& gate, const Ids& shifts, double delta,
                      const Vec& x, const Vec& y) {
    if (x.size() != gate.q.size() || y.size() != gate.l.size() ||
        !Gate::finite(x) || !Gate::finite(y)) return Decision::invalid_point;
    try {
        auto g = gate.product(x);
        Z f, slack;
        for (int i = 0; i < gate.p.rows(); ++i) {
            f += Z(x[i])*(Z(.5)*g[i]+Z(gate.q[i]));
            g[i] += Z(gate.q[i]);
        }
        for (int i = 0; i < gate.a.rows(); ++i) {
            Z ax = gate.dot(i,x);
            if ((gate.l[i] != -inf && (ax-Z(gate.l[i])).sign() < 0) ||
                (gate.u[i] != inf && (ax-Z(gate.u[i])).sign() > 0))
                return Decision::infeasible_point;
            if (!y[i]) continue;
            double b = y[i] > 0 ? gate.u[i] : gate.l[i];
            if (!std::isfinite(b)) return Decision::invalid_point;
            slack += Z(y[i])*(Z(b)-ax);
            gate.add_row(g,i,y[i]);
        }
        Z two = Z(2.)*Z(delta), gap = two*slack;
        for (int i = 0; i < gate.p.rows(); ++i) {
            Z z = g[i]*Z(std::ldexp(1.,shifts[i]));
            gap += z*z;
        }
        // All terms have been scaled by 2 delta. No division is rounded.
        Z high = two*f, low = high-gap;
        Z distance = low.sign() > 0 ? low : high.sign() < 0 ? -high : Z{};
        return (gap - Z(gate.tol)*(two+distance)).sign() <= 0
            ? Decision::certified : Decision::above_budget;
    } catch (objective::proof::TooWide&) { return Decision::arithmetic_limit; }
}
} // namespace impl

inline bool verify_factor(const Csr& p, const Proof& proof) {
    return impl::valid(p, impl::scales(p), proof);
}

// Own a snapshot of P so that modifying the caller's storage cannot reuse
// a stale bound. The prepared proof can be shared across original RHS data.
class Prepared {
    const Csr p_;
    const Ids shifts_;
    const Proof proof_;
public:
    explicit Prepared(const Csr& p)
        : p_(p), shifts_(impl::scales(p_)), proof_(impl::propose(p_,shifts_)) {}
    bool valid() const { return proof_.delta > 0; }
    const Proof& proof() const { return proof_; }

    Decision check(const Csr& a, const Vec& q, const Vec& l, const Vec& u,
                   const Vec& x, const Vec& y, double tau=1e-7) const {
        impl::Gate gate{p_,a,q,l,u,tau,{},{},{},{}};
        gate.validate();
        if (!valid()) return Decision::no_curvature;
        return impl::check(gate,shifts_,proof_.delta,x,y);
    }
};

struct Report {
    Decision decision = Decision::no_curvature;
    Vec x, y; // Only populated on success. y is auxiliary, not certified KKT.
    Proof proof;
};

inline Report solve(const Csr& p, const Csr& a, const Vec& q,
                    const Vec& l, const Vec& u, double tau=1e-7) {
    impl::Gate{p,a,q,l,u,tau,{},{},{},{}}.validate();
    Prepared prepared(p);
    Report r;
    if (!prepared.valid()) return r; // includes singular/indefinite Hessians
    auto raw = Solver(p,a).solve(q,l,u);
    if (raw.status != Status::solved) {
        r.decision = Decision::no_solution;
        return r;
    }
    r.decision = prepared.check(a,q,l,u,raw.x,raw.y,tau);
    if (r.decision == Decision::certified) {
        r.x = std::move(raw.x);
        r.y = std::move(raw.y);
        r.proof = prepared.proof();
    }
    return r;
}
} // namespace xqp::curvature
