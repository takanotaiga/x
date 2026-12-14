// Opt-in, exact active-face rescue for small convex QPs. See PLAN.md.
#pragma once

#include "../certified-box/objective.hpp"

namespace xqp::face {
using objective::AssumePSD;

// Mathematical value = numerator * 2^exponent / denominator.
// No implicit conversion to a floating point solution.
struct Scalar {
    int numerator = 0, denominator = 1, exponent = 0;
};
struct Witness {
    std::vector<Scalar> x, y;
};
struct Report {
    objective::Outcome base;
    std::optional<Witness> rescue;
    int attempts = 0;
};

namespace impl {
using I = std::int64_t;
using Z = objective::proof::D<288>;
constexpr int n_limit = 64, m_limit = 192, bound = 1 << 29;
constexpr I common_limit = (I(1) << 53) - 1;
constexpr I first = 1000000007, second = 1000000009;
static_assert(2 * I(bound) * bound < first * second);
static_assert(second * second < std::numeric_limits<I>::max());

// Modular arithmetic generates proposals only. All products of two residues
// fit in int64_t; no representation of the floating point rows is rounded.
template<I Prime>
struct Field {
    static I power(I a, I n) {
        I s = 1;
        while (n) {
            if (n & 1) s = s * a % Prime;
            a = a * a % Prime;
            n >>= 1;
        }
        return s;
    }
    static I two(int exponent) {
        return exponent < 0 ? power((Prime + 1) / 2, -exponent) : power(2, exponent);
    }
    static I reduce(double z) {
        auto bits = std::bit_cast<std::uint64_t>(z);
        int e = int((bits >> 52) & 2047);
        if (e == 2047) throw std::invalid_argument("nonfinite KKT input");
        auto mantissa = bits & ((std::uint64_t(1) << 52) - 1);
        if (e) mantissa |= std::uint64_t(1) << 52;
        if (!mantissa) return 0;
        I residue = (I(mantissa) % Prime) * two(e ? e - 1075 : -1074) % Prime;
        return (bits >> 63) && residue ? Prime - residue : residue;
    }

    // Solve [P A_W'; A_W 0] [x; y_W] = [-q; b_W] over F_p.
    // In a singular system set free coordinates to zero. A bad prime or an
    // unfortunate free-variable choice may lose coverage, not certify an error.
    static std::optional<std::vector<I>> solve(const Csr& p, const Csr& a,
                    const Vec& q, const Vec& l, const Vec& u, const Ids& side) {
        const int n = p.rows(), m = a.rows();
        const int k = n + int(std::count_if(side.begin(),side.end(),[](int s){ return s != 0; }));
        std::vector<std::vector<I>> mat(k, std::vector<I>(k+1));
        for (int i = 0; i < n; ++i) {
            for (int t = p.ptr[i]; t < p.ptr[i+1]; ++t)
                mat[i][p.col[t]] = mat[p.col[t]][i] = reduce(p.val[t]);
            mat[i][k] = reduce(-q[i]);
        }
        int row = n;
        for (int i = 0; i < m; ++i) if (side[i]) {
            for (int t = a.ptr[i]; t < a.ptr[i+1]; ++t)
                mat[row][a.col[t]] = mat[a.col[t]][row] = reduce(a.val[t]);
            mat[row++][k] = reduce(side[i] > 0 ? u[i] : l[i]);
        }
        Ids pivot;
        for (int j = 0; j < k; ++j) {
            int r = int(pivot.size()), s = r;
            while (s < k && !mat[s][j]) ++s;
            if (s == k) continue;
            mat[r].swap(mat[s]);
            I inverse = power(mat[r][j], Prime - 2);
            for (int t = j; t <= k; ++t) mat[r][t] = mat[r][t] * inverse % Prime;
            for (int i = r+1; i < k; ++i) if (I factor = mat[i][j]) {
                for (int t = j; t <= k; ++t)
                    mat[i][t] = (mat[i][t] + Prime - factor * mat[r][t] % Prime) % Prime;
            }
            pivot.push_back(j);
        }
        for (int i = int(pivot.size()); i < k; ++i)
            if (mat[i][k]) return std::nullopt;
        std::vector<I> solution(k);
        for (int i = int(pivot.size())-1; i >= 0; --i) {
            I v = mat[i][k];
            for (int j = pivot[i]+1; j < k; ++j)
                v = (v + Prime - mat[i][j] * solution[j] % Prime) % Prime;
            solution[pivot[i]] = v;
        }
        return solution;
    }
};

// CRT with adjacent odd primes. Recover a small signed fraction by the
// extended Euclidean algorithm. The coefficient magnitudes are bounded by M:
// consecutive coefficients alternate in sign, growing up to M / gcd(M, r).
inline std::optional<Scalar> rational(I a, I b, int exponent) {
    constexpr I mod = first * second;
    static_assert(second - first == 2);
    // first == -2 (mod second)
    I t = (a + second - b) * ((second+1)/2) % second;
    I r0 = mod, r1 = a + first * t, t0 = 0, t1 = 1;
    if (!r1) return Scalar{};
    while (r1 > bound) {
        I q = r0 / r1, r2 = r0 % r1, t2 = t0 - q*t1;
        r0 = r1; r1 = r2; t0 = t1; t1 = t2;
    }
    if (!r1 || !t1 || std::abs(t1) > bound) return std::nullopt;
    if (t1 < 0) { r1 = -r1; t1 = -t1; }
    while (t1 % 2 == 0) { t1 /= 2; --exponent; }
    if (exponent < -1074 || exponent > 1023) return std::nullopt;
    return Scalar{int(r1),int(t1),exponent};
}

inline bool extend(I& common, const Scalar& z) {
    if (z.denominator <= 0 || z.denominator > bound ||
        z.numerator < -bound || z.numerator > bound ||
        z.exponent < -1074 || z.exponent > 1023) return false;
    I factor = z.denominator / std::gcd(common, I(z.denominator));
    if (common > common_limit / factor) return false;
    common *= factor;
    return true;
}

inline Z scaled(I common, const Scalar& z) {
    std::uint64_t bits = z.exponent >= -1022
        ? std::uint64_t(z.exponent + 1023) << 52
        : std::uint64_t(1) << (z.exponent + 1074);
    return Z(double(common / z.denominator)) * Z(double(z.numerator))
         * Z(std::bit_cast<double>(bits));
}

// Validate the original KKT conditions, never just the reduced system. Clear
// one common positive denominator exactly; all remaining factors are dyadic.
inline bool check(const Csr& p, const Csr& a, const Vec& q,
                  const Vec& l, const Vec& u, const Witness& w) {
    if (w.x.size() != q.size() || w.y.size() != l.size()) return false;
    I common = 1;
    for (const auto& z : w.x) if (!extend(common,z)) return false;
    for (const auto& z : w.y) if (!extend(common,z)) return false;
    const Z d{double(common)};
    std::vector<Z> x, g;
    for (int j = 0; j < p.rows(); ++j) {
        x.push_back(scaled(common,w.x[j]));
        g.push_back(d * Z(q[j]));
    }
    for (int i = 0; i < p.rows(); ++i) {
        for (int k = p.ptr[i]; k < p.ptr[i+1]; ++k) {
            int j = p.col[k];
            g[i] += Z(p.val[k]) * x[j];
            if (i != j) g[j] += Z(p.val[k]) * x[i];
        }
    }
    for (int i = 0; i < a.rows(); ++i) {
        Z ax, y = scaled(common,w.y[i]);
        for (int k = a.ptr[i]; k < a.ptr[i+1]; ++k) {
            int j = a.col[k];
            ax += Z(a.val[k]) * x[j];
            if (y.sign()) g[j] += Z(a.val[k]) * y;
        }
        if (l[i] != -inf && (ax - d*Z(l[i])).sign() < 0) return false;
        if (u[i] != inf && (ax - d*Z(u[i])).sign() > 0) return false;
        if (y.sign()) {
            double b = y.sign() > 0 ? u[i] : l[i];
            if (!std::isfinite(b) || (ax - d*Z(b)).sign()) return false;
        }
    }
    return std::all_of(g.begin(),g.end(),[](const Z& z){ return !z.sign(); });
}

// Four deterministic proposals. Tolerances influence proposals, never proofs.
inline Ids choose(const Csr& a, const Vec& l, const Vec& u, const Result& raw, int mode) {
    Ids active(a.rows());
    for (int i = 0; i < a.rows(); ++i) {
        if (l[i] == u[i]) { active[i] = 1; continue; }
        if (mode == 3) continue;
        int side = (raw.y[i] > 0) - (raw.y[i] < 0);
        if ((side > 0 && u[i] == inf) || (side < 0 && l[i] == -inf)) side = 0;
        if (mode == 0) { active[i] = side; continue; }
        double ax = a.dot(i,raw.x);
        if (!std::isfinite(ax)) continue;
        double low = std::abs(ax-l[i]), high = std::abs(ax-u[i]);
        bool at_low = low <= 1e-6*(1+std::abs(ax)) && l[i] != -inf;
        bool at_high = high <= 1e-6*(1+std::abs(ax)) && u[i] != inf;
        if (mode == 1) {
            if ((side < 0 && at_low) || (side > 0 && at_high)) active[i] = side;
        } else if (at_low || at_high) {
            active[i] = high < low ? 1 : -1;
        }
    }
    return active;
}

inline bool small(const Csr& p, const Csr& a) {
    return p.rows() <= n_limit && a.rows() <= m_limit;
}
} // namespace impl

// Use on the original, validated problem, not a rounded/scaled reduction.
// Caller must establish P is PSD as with objective::solve.
inline bool verify(AssumePSD, const Csr& p, const Csr& a, const Vec& q,
                   const Vec& l, const Vec& u, const Witness& w) {
    objective::proof::Gate<288>{p,a,q,l,u,0,{},{},{},{}}.validate();
    if (!impl::small(p,a)) return false;
    try { return impl::check(p,a,q,l,u,w); }
    catch (objective::proof::TooWide&) { return false; }
}

inline Report solve(AssumePSD tag, const Csr& p, const Csr& a, const Vec& q,
                    const Vec& l, const Vec& u, double tau = 1e-7) {
    using namespace impl;
    Report out{objective::solve(tag,p,a,q,l,u,tau),std::nullopt,0};
    if (out.base.decision != objective::Decision::uncertified || !small(p,a) ||
        !out.base.stock || out.base.stock->status != Status::solved) return out;
    const auto& raw = *out.base.stock;
    if (raw.x.size() != q.size() || raw.y.size() != l.size() ||
        !objective::proof::Gate<288>::finite(raw.x) ||
        !objective::proof::Gate<288>::finite(raw.y)) return out;
    std::vector<Ids> seen;
    for (int mode = 0; mode < 4; ++mode) {
        auto side = choose(a,l,u,raw,mode);
        if (std::find(seen.begin(),seen.end(),side) != seen.end()) continue;
        seen.push_back(side);
        ++out.attempts;
        auto r = Field<first>::solve(p,a,q,l,u,side);
        if (!r) continue;
        auto s = Field<second>::solve(p,a,q,l,u,side);
        if (!s) continue;
        // First reconstruct directly, then balance by stock's exponent to
        // allow tiny multipliers or large variables with a small significand.
        for (bool balance : {false,true}) {
            Witness w;
            w.x.resize(q.size()); w.y.resize(l.size());
            size_t k = 0;
            auto take = [&](Scalar& z, double guess) {
                int e = balance && guess ? std::ilogb(std::abs(guess)) : 0;
                auto value = rational((*r)[k] * Field<first>::two(-e) % first,
                                      (*s)[k] * Field<second>::two(-e) % second,e);
                ++k;
                if (!value) return false;
                z = *value;
                return true;
            };
            bool done = true;
            for (size_t j = 0; j < q.size() && done; ++j) done = take(w.x[j],raw.x[j]);
            for (size_t i = 0; i < l.size() && done; ++i)
                if (side[i]) done = take(w.y[i],raw.y[i]);
            if (done && verify(tag,p,a,q,l,u,w)) {
                out.rescue = std::move(w);
                return out;
            }
        }
    }
    return out;
}
} // namespace xqp::face
