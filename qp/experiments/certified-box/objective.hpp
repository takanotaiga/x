// Independent experiment; no changes to xqp::Solver or its success criteria.
#pragma once

#include "../../qp.hpp"
#include <optional>

#if defined(__FAST_MATH__) || (defined(__FINITE_MATH_ONLY__) && __FINITE_MATH_ONLY__)
#error "objective gate requires ordinary IEEE binary64; do not enable fast math"
#endif

namespace xqp::objective {

// Explicit caller precondition, NOT a check that P is positive semidefinite.
struct AssumePSD {};
enum class Decision { uncertified, corner_exact, stock_exact, stock_bounded,
                      projected_exact, projected_bounded, separating_ray, recession_ray };
enum class Reason { verified, no_cover, invalid_witness, infeasible_point,
                    above_budget, inconclusive_solver, limb_limit };

struct Outcome {
    Decision decision = Decision::uncertified;
    Reason reason = Reason::inconclusive_solver;
    Vec x;                       // Only certified primal points appear here.
    std::optional<Result> stock; // Untouched diagnostics, including untrusted x/y.
    bool tried_corner = false;   // A successful pre-pass never starts stock.
};

namespace proof {
using U32 = std::uint32_t;
using U64 = std::uint64_t;
static_assert(sizeof(double) == sizeof(U64) && std::numeric_limits<double>::is_iec559 &&
              std::numeric_limits<double>::digits == 53);
struct TooWide {};

// Exact dyadic (-1)^neg * 2^e * unsigned little-endian limbs. Only shallow
// expressions in binary64 inputs occur here; the cap rejects, never truncates.
template<unsigned Cap>
class D {
    static_assert(Cap >= 2 && Cap <= 288);
    int e = 0;
    bool neg = false;
    std::vector<U32> d;

    void trim() {
        while (!d.empty() && !d.back()) d.pop_back();
        if (d.empty()) { neg = false; e = 0; }
    }
    void align(int target) {
        if (target == e) return;
        unsigned shift = static_cast<unsigned>(e-target);
        unsigned whole = shift/32, part = shift%32;
        auto len = d.size() + whole + (part != 0);
        if (len > Cap) throw TooWide{};
        std::vector<U32> t(len);
        for (size_t i = 0; i < d.size(); ++i) {
            t[i+whole] |= d[i] << part;
            if (part) t[i+whole+1] |= d[i] >> (32-part);
        }
        d.swap(t); e = target;
        trim();
    }
public:
    D() = default;
    explicit D(double x) {
        U64 bits = std::bit_cast<U64>(x);
        unsigned exp = unsigned(bits >> 52) & 2047u;
        if (exp == 2047) throw std::invalid_argument("nonfinite dyadic");
        U64 m = (bits & ((U64(1)<<52) - 1)) | (exp ? U64(1)<<52 : 0);
        if (!m) return;
        e = exp ? int(exp)-1075 : -1074;
        neg = (bits >> 63) != 0;
        d.push_back(U32(m));
        if (m >> 32) d.push_back(U32(m >> 32));
    }
    int sign() const { return d.empty() ? 0 : neg ? -1 : 1; }
    D operator-() const {
        D r(*this);
        if (!d.empty()) r.neg = !neg;
        return r;
    }
    D& operator+=(D b) {
        if (b.d.empty()) return *this;
        if (d.empty()) return *this = std::move(b);
        int target = std::min(e,b.e);
        align(target); b.align(target);
        if (d.size() < b.d.size() ||
            (d.size() == b.d.size() && neg != b.neg &&
             std::lexicographical_compare(d.rbegin(),d.rend(),b.d.rbegin(),b.d.rend()))) {
            d.swap(b.d); std::swap(neg,b.neg);
        }
        U64 carry = 0;
        bool add = neg == b.neg;
        for (size_t i = 0; i < d.size(); ++i) {
            U64 t = carry + (i < b.d.size() ? b.d[i] : U64(0));
            U64 z = add ? U64(d[i])+t : U64(d[i])-t;
            d[i] = U32(z);
            carry = add ? z>>32 : z>>63;
        }
        if (carry) {
            if (!add || d.size() >= Cap) throw TooWide{};
            d.push_back(U32(carry));
        }
        trim();
        return *this;
    }
    friend D operator+(D a, const D& b) { a += b; return a; }
    friend D operator-(D a, const D& b) { a += -b; return a; }
    friend D operator*(const D& a, const D& b) {
        D r;
        if (a.d.empty() || b.d.empty()) return r;
        size_t len = a.d.size()+b.d.size();
        if (len > Cap) throw TooWide{};
        r.d.resize(len);
        r.neg = a.neg != b.neg;
        r.e = a.e+b.e;
        for (size_t i = 0; i < a.d.size(); ++i) {
            U64 carry = 0;
            for (size_t j = 0; j < b.d.size(); ++j) {
                U64 t = U64(a.d[i])*b.d[j] + r.d[i+j] + carry;
                r.d[i+j] = U32(t); carry = t >> 32;
            }
            r.d[i+b.d.size()] = U32(carry);
        }
        r.trim();
        return r;
    }
};

// Orient a spanning forest so that tilted variables suggest signs for their
// zero-cost neighbours. Cycles and conflicts can make the proposal bad; only
// a full, independent zero-gap test can authorize this exit.
struct Forest {
    Ids parent, phase;
    explicit Forest(int n): parent(n,-1), phase(n,1) {}
    int root(int i) {
        int j = parent[i];
        if (j < 0) return i;
        int r = root(j);
        phase[i] *= phase[j];
        return parent[i] = r;
    }
    void link(int i, int j, int sign) {
        int a = root(i), b = root(j);
        if (a == b) return;
        if (parent[a] > parent[b]) std::swap(a,b);
        parent[a] += parent[b];
        parent[b] = a;
        phase[b] = phase[i]*phase[j]*sign;
    }
};

template<unsigned Cap>
struct Gate {
    using Z = D<Cap>;
    using Exact = std::vector<Z>;
    const Csr &p, &a;
    const Vec &q, &l, &u;
    double tol;
    Vec lo, hi, inner_lo, inner_hi;

    static bool finite(const Vec& v) {
        return std::all_of(v.begin(),v.end(),[](double x){ return std::isfinite(x); });
    }
    void validate() const {
        if (p.ptr.size() < 2 || a.ptr.empty() ||
            p.ptr.size()+a.ptr.size() >= size_t(std::numeric_limits<int>::max()) ||
            q.size()+1 != p.ptr.size() || l.size()+1 != a.ptr.size() ||
            u.size() != l.size() || !finite(q) || !std::isfinite(tol) || tol < 0)
            throw std::invalid_argument("invalid dimensions, q or gap tolerance");
        p.validate(p.rows(),true);
        a.validate(p.rows(),false);
        for (int i = 0; i < a.rows(); ++i)
            if (!(l[i] <= u[i]) || l[i] == inf || u[i] == -inf)
                throw std::invalid_argument("invalid bounds");
    }

    // Constrain a coordinate by an OUTER bound. The division is only a
    // proposal. Its orientation is proved by an exact multiply-back.
    void bound(int j, double v, double b, bool lower) {
        if (!std::isfinite(b)) return;
        double t = b/v;
        if (!std::isfinite(t)) return;
        auto valid = [&] {
            int s = (Z(t)*Z(v)-Z(b)).sign();
            return (lower == (v>0)) ? s <= 0 : s >= 0;
        };
        if (!valid()) t = std::nextafter(t,lower ? -inf : inf);
        if (!std::isfinite(t) || !valid()) return;
        // Also keep an inward proposal for a last-ulp singleton repair.
        // It is never used in a proof: check() revalidates every row.
        double inner = (Z(t)*Z(v)-Z(b)).sign()
            ? std::nextafter(t,lower ? inf : -inf) : t;
        if (lower) {
            lo[j] = std::max(lo[j],t);
            inner_lo[j] = std::max(inner_lo[j],inner);
        } else {
            hi[j] = std::min(hi[j],t);
            inner_hi[j] = std::min(inner_hi[j],inner);
        }
    }
    bool cover() {
        lo.assign(q.size(),-inf); hi.assign(q.size(),inf);
        inner_lo = lo; inner_hi = hi;
        for (int i = 0; i < a.rows(); ++i) {
            int k = a.ptr[i];
            if (a.ptr[i+1]-k != 1 || !a.val[k]) continue;
            double v = a.val[k];
            bound(a.col[k],v,l[i],v>0);
            bound(a.col[k],v,u[i],v<0);
        }
        for (int j = 0; j < p.rows(); ++j)
            if (!(lo[j] <= hi[j]) || lo[j] == -inf || hi[j] == inf) return false;
        return true;
    }
    Vec propose() const {
        Ids sign(q.size());
        for (int j = 0; j < p.rows(); ++j) sign[j] = (q[j]<0)-(q[j]>0);
        if (std::find(sign.begin(),sign.end(),0) != sign.end()) {
            Forest f(p.rows());
            for (int i = 0; i < p.rows(); ++i)
                for (int k = p.ptr[i]; k < p.ptr[i+1]; ++k)
                    if (i != p.col[k] && p.val[k])
                        f.link(i,p.col[k],p.val[k] < 0 ? 1 : -1);
            Ids tilt(q.size());
            for (int i = 0; i < p.rows(); ++i) {
                int r = f.root(i);
                if (sign[i] && !tilt[r]) tilt[r] = sign[i]*f.phase[i];
            }
            for (int i = 0; i < p.rows(); ++i)
                if (!sign[i]) sign[i] = tilt[f.root(i)] * f.phase[i];
        }
        Vec x(q.size());
        for (int i = 0; i < p.rows(); ++i)
            x[i] = sign[i] > 0 ? hi[i] : sign[i] < 0 ? lo[i] : std::clamp(0.,lo[i],hi[i]);
        return x;
    }

    Exact product(const Vec& x) const {
        Exact px(q.size());
        for (int i = 0; i < p.rows(); ++i)
            for (int k = p.ptr[i]; k < p.ptr[i+1]; ++k) {
                int j = p.col[k];
                px[i] += Z(p.val[k])*Z(x[j]);
                if (j != i) px[j] += Z(p.val[k])*Z(x[i]);
            }
        return px;
    }
    Z dot(int i, const Vec& x) const {
        Z sum;
        for (int k = a.ptr[i]; k < a.ptr[i+1]; ++k)
            sum += Z(a.val[k])*Z(x[a.col[k]]);
        return sum;
    }
    void add_row(Exact& dest, int i, double v) const {
        for (int k = a.ptr[i]; k < a.ptr[i+1]; ++k)
            dest[a.col[k]] += Z(v)*Z(a.val[k]);
    }
    static bool zero(const Exact& v) {
        return std::all_of(v.begin(),v.end(),[](const Z& x){ return !x.sign(); });
    }
    bool separation(const Vec& y) const {
        if (y.size() != l.size() || !finite(y)) return false;
        Exact at(q.size()); Z support;
        for (int i = 0; i < a.rows(); ++i) if (y[i]) {
            double b = y[i]>0 ? u[i] : l[i];
            if (!std::isfinite(b)) return false;
            add_row(at,i,y[i]);
            support += Z(y[i])*Z(b);
        }
        return support.sign() < 0 && zero(at);
    }
    bool recession(const Vec& d) const {
        if (d.size() != q.size() || !finite(d) || !zero(product(d))) return false;
        Z slope;
        for (int j = 0; j < p.rows(); ++j) slope += Z(q[j])*Z(d[j]);
        if (slope.sign() >= 0) return false;
        for (int i = 0; i < a.rows(); ++i) {
            int s = dot(i,d).sign();
            if ((s>0 && u[i]!=inf) || (s<0 && l[i]!=-inf)) return false;
        }
        return true; // Implies unboundedness only with a separate feasible point.
    }

    // y is an auxiliary multiplier, NOT assumed to be dual optimal. With
    // g = Px+q+A'y and b the signed row endpoints, G bounds f(x)-f*.
    Reason check(const Vec& x, const Vec* y, bool& exact) const {
        if (x.size() != q.size() || !finite(x) ||
            (y && (y->size() != l.size() || !finite(*y)))) return Reason::invalid_witness;
        Exact g = product(x);
        Z f, gap;
        for (int j = 0; j < p.rows(); ++j) {
            if (y) f += Z(x[j]) * (Z(.5)*g[j]+Z(q[j]));
            g[j] += Z(q[j]);
        }
        for (int i = 0; i < a.rows(); ++i) {
            Z ax = dot(i,x);
            if ((l[i]!=-inf && (ax-Z(l[i])).sign()<0) ||
                (u[i]!=inf && (ax-Z(u[i])).sign()>0)) return Reason::infeasible_point;
            if (y && (*y)[i]) {
                double t = (*y)[i], b = t>0 ? u[i] : l[i];
                if (!std::isfinite(b)) return Reason::invalid_witness;
                gap += Z(t)*(Z(b)-ax);
                add_row(g,i,t);
            }
        }
        for (int j = 0; j < p.rows(); ++j) {
            int s = g[j].sign();
            double z = s>0 ? lo[j] : hi[j];
            if (!y && s && x[j]!=z) return Reason::above_budget;
            if (s) gap += g[j]*(Z(x[j])-Z(z));
        }
        if (gap.sign() < 0) return Reason::invalid_witness;
        exact = !gap.sign();
        if (exact) return Reason::verified;
        if (!y) return Reason::above_budget;
        Z lower = f-gap;
        Z distance = lower.sign()>0 ? lower : f.sign()<0 ? -f : Z{};
        return (gap-Z(tol)*(Z(1)+distance)).sign() <= 0
               ? Reason::verified : Reason::above_budget;
    }

    Outcome run(std::optional<Result> supplied) {
        validate();
        Outcome out;
        bool repair = !supplied;
        out.stock = std::move(supplied);
        try {
            bool covered = cover();
            bool exact = false;
            if (!out.stock && covered) {
                out.tried_corner = true;
                Vec x = propose();
                if (check(x,nullptr,exact)==Reason::verified && exact) {
                    out.decision = Decision::corner_exact;
                    out.reason = Reason::verified;
                    out.x = std::move(x);
                    return out;
                }
            }
            if (!out.stock) out.stock = Solver(p,a).solve(q,l,u);
            const auto& s = *out.stock;
            if (s.status == Status::solved) {
                out.reason = covered ? check(s.x,&s.y,exact) : Reason::no_cover;
                if (out.reason == Reason::verified) {
                    out.decision = exact ? Decision::stock_exact : Decision::stock_bounded;
                    out.x = s.x;
                } else if (repair && out.reason == Reason::infeasible_point) {
                    Vec x = s.x;
                    for (int j = 0; j < p.rows(); ++j) {
                        if (inner_lo[j] > inner_hi[j]) return out;
                        x[j] = std::clamp(x[j],inner_lo[j],inner_hi[j]);
                    }
                    if (x != s.x) {
                        out.reason = check(x,&s.y,exact);
                        if (out.reason == Reason::verified) {
                            out.decision = exact ? Decision::projected_exact : Decision::projected_bounded;
                            out.x = std::move(x);
                        }
                    }
                }
            } else if (s.status == Status::primal_infeasible) {
                out.reason = Reason::invalid_witness;
                if (separation(s.certificate)) {
                    out.reason = Reason::verified;
                    out.decision = Decision::separating_ray;
                }
            } else if (s.status == Status::dual_infeasible) {
                out.reason = Reason::invalid_witness;
                if (recession(s.certificate)) {
                    out.reason = Reason::verified;
                    out.decision = Decision::recession_ray;
                }
            }
        } catch (TooWide&) {
            out.reason = Reason::limb_limit;
        }
        return out;
    }
};
} // namespace proof

// Inspect an existing stock result without solving again. tau bounds
// (f(x)-f*) / (1+|f*|). Passing zero requests exact optimality.
template<unsigned Cap = 288>
Outcome inspect(AssumePSD, const Csr& p, const Csr& a, const Vec& q, const Vec& l,
                const Vec& u, Result stock, double tau = 1e-7) {
    return proof::Gate<Cap>{p,a,q,l,u,tau,{},{},{},{}}.run(std::move(stock));
}

template<unsigned Cap = 288>
Outcome solve(AssumePSD, const Csr& p, const Csr& a, const Vec& q, const Vec& l,
              const Vec& u, double tau = 1e-7) {
    return proof::Gate<Cap>{p,a,q,l,u,tau,{},{},{},{}}.run(std::nullopt);
}
} // namespace xqp::objective
