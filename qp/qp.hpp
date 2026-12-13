// xqp: dependency-free convex QP solver. See README for the input contract.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <vector>
#include <utility>

namespace xqp {
using Vec = std::vector<double>;
using Ids = std::vector<int>;
inline constexpr double inf = std::numeric_limits<double>::infinity();

// Sorted unique columns in each row. P stores the LOWER triangle only.
struct Csr {
    Ids ptr{0}, col;
    Vec val;
    int rows() const { return static_cast<int>(ptr.size()) - 1; }

    void validate(int n, bool lower) const {
        if (ptr.empty() || ptr.size() > static_cast<size_t>(std::numeric_limits<int>::max()) ||
            col.size() != val.size() || ptr.front() != 0 ||
            static_cast<size_t>(ptr.back()) != col.size())
            throw std::invalid_argument("bad CSR size");
        for (int i = 0; i < rows(); ++i) {
            if (ptr[i] > ptr[i+1] || ptr[i+1] > ptr.back())
                throw std::invalid_argument("bad CSR offset");
            int prev = -1;
            for (int k = ptr[i]; k < ptr[i+1]; ++k) {
                int j = col[k];
                if (j <= prev || j >= n || (lower && j > i) || !std::isfinite(val[k]))
                    throw std::invalid_argument("bad CSR entry");
                if (lower && i == j && val[k] < 0)
                    throw std::invalid_argument("negative Hessian diagonal");
                prev = j;
            }
        }
    }
    double dot(int i, const Vec& x) const {
        double s = 0;
        for (int k = ptr[i]; k < ptr[i+1]; ++k) s += val[k] * x[col[k]];
        return s;
    }
    void add(int i, double a, Vec& x) const {
        for (int k = ptr[i]; k < ptr[i+1]; ++k) x[col[k]] += a * val[k];
    }
    void symmetric_product(const Vec& x, Vec& out) const {
        std::fill(out.begin(), out.end(), 0.);
        for (int i = 0; i < rows(); ++i) {
            double s = 0;
            for (int k = ptr[i]; k < ptr[i+1]; ++k) {
                int j = col[k];
                s += val[k] * x[j];
                if (i != j) out[j] += val[k] * x[i];
            }
            out[i] += s;
        }
    }
};

enum class Status { solved, primal_infeasible, dual_infeasible, limit, numerical, profile_limit };
struct Options {
    double abs_tol = 1e-7, rel_tol = 1e-7;
    int max_admm = 4000, max_newton = 12;
    size_t max_profile = 24u * 1024u * 1024u; // doubles
};
struct Result {
    Status status = Status::limit;
    Vec x, y, certificate;
    int newton = 0, admm = 0, factorizations = 0, interior = 0;
};

namespace detail {
inline double norm(const Vec& x) {
    double r = 0;
    for (double u : x) {
        if (!std::isfinite(u)) return inf;
        r = std::max(r, std::abs(u));
    }
    return r;
}

// Skyline LDL^T. Insert each multiplier just after the last primal it touches.
// Local stencils then retain bounded profile even for long horizons.
struct Profile {
    Ids xmap, ymap, first;
    std::vector<size_t> off;
    Vec data, scratch;
    bool overflow = false;
    double& at(int i, int j) { return data[off[i] + (j - first[i])]; }

    bool build(const Csr& p, const Csr& a, const Ids& active,
               double shift, const Vec& penalty_inv, size_t budget) {
        const int n = p.rows(), m = a.rows();
        Ids head(n, -1), next(m);
        for (int i = m-1; i >= 0; --i) if (active[i]) {
            int j = a.ptr[i] == a.ptr[i+1] ? 0 : a.col[a.ptr[i+1]-1];
            next[i] = head[j];
            head[j] = i;
        }
        xmap.resize(n);
        ymap.assign(m, -1);
        int r = 0;
        for (int j = 0; j < n; ++j) {
            xmap[j] = r++;
            for (int i = head[j]; i >= 0; i = next[i]) ymap[i] = r++;
        }
        first.resize(r);
        off.resize(r+1);
        for (int j = 0; j < n; ++j)
            first[xmap[j]] = p.ptr[j] == p.ptr[j+1] ? xmap[j] : xmap[p.col[p.ptr[j]]];
        for (int i = 0; i < m; ++i) if (active[i])
            first[ymap[i]] = a.ptr[i] == a.ptr[i+1] ? ymap[i] : xmap[a.col[a.ptr[i]]];
        off[0] = 0;
        overflow = false;
        for (int i = 0; i < r; ++i) {
            size_t width = static_cast<size_t>(i - first[i]) + 1;
            if (width > budget - off[i]) { overflow = true; return false; }
            off[i+1] = off[i] + width;
        }
        data.assign(off.back(), 0.);
        for (int j = 0; j < n; ++j) {
            int t = xmap[j];
            at(t,t) = shift;
            for (int k = p.ptr[j]; k < p.ptr[j+1]; ++k)
                at(t,xmap[p.col[k]]) += p.val[k];
        }
        for (int i = 0; i < m; ++i) if (active[i]) {
            int t = ymap[i];
            at(t,t) = -penalty_inv[i];
            for (int k = a.ptr[i]; k < a.ptr[i+1]; ++k) at(t,xmap[a.col[k]]) = a.val[k];
        }
        scratch.resize(r);
        for (int i = 0; i < r; ++i) {
            double d = at(i,i);
            for (int j = first[i]; j < i; ++j) {
                double v = at(i,j);
                for (int k = std::max(first[i], first[j]); k < j; ++k)
                    v -= scratch[k] * at(j,k);
                scratch[j] = v;
                at(i,j) = v * at(j,j);
                d -= v * at(i,j);
            }
            if (!std::isfinite(d) || !std::isfinite(1. / d)) return false;
            at(i,i) = 1. / d;
        }
        return true;
    }
    void solve(Vec& x, Vec& y) {
        const int r = static_cast<int>(first.size());
        for (size_t i = 0; i < x.size(); ++i) scratch[xmap[i]] = x[i];
        for (size_t i = 0; i < y.size(); ++i) if (ymap[i] >= 0) scratch[ymap[i]] = y[i];
        for (int i = 0; i < r; ++i) {
            double t = scratch[i];
            for (int j = first[i]; j < i; ++j) t -= at(i,j) * scratch[j];
            scratch[i] = t;
        }
        for (int i = 0; i < r; ++i) scratch[i] *= at(i,i);
        for (int i = r-1; i >= 0; --i) {
            double t = scratch[i];
            for (int j = first[i]; j < i; ++j) scratch[j] -= at(i,j) * t;
        }
        for (size_t i = 0; i < x.size(); ++i) x[i] = scratch[xmap[i]];
        for (size_t i = 0; i < y.size(); ++i) y[i] = ymap[i] < 0 ? 0. : scratch[ymap[i]];
    }
};
} // namespace detail

class Solver {
    Csr p, a;
    Options opt;
    int n, m;
    detail::Profile factor;
    Vec diag, grad, aty, ax, row_scale;
    Ids active, cached, zero_rows;
    bool separable = true, ready = false;
    double accumulation_scale = 0;

    // Check primal feasibility and the normal cone together via projection.
    bool optimal(const Vec& q, const Vec& l, const Vec& u, const Result& s) {
        double sx = detail::norm(s.x), sy = detail::norm(s.y);
        if (!std::isfinite(sx) || !std::isfinite(sy)) return false;
        p.symmetric_product(s.x, grad);
        std::fill(aty.begin(), aty.end(), 0.);
        bool ok = true;
        // A huge free row or one large stationarity term must not hide
        // violations elsewhere. Cap relative slack near singular systems;
        // allow a few floating-point roundoff units at extreme scales.
        auto tolerance = [&](double scale) {
            return opt.abs_tol + std::min(opt.abs_tol,opt.rel_tol*scale)
                 + 16*std::numeric_limits<double>::epsilon()*scale;
        };
        for (int i = 0; i < m; ++i) {
            double z = ax[i] = a.dot(i,s.x);
            if (!std::isfinite(z)) return false;
            double w = std::clamp(z+s.y[i],l[i],u[i]);
            if (!std::isfinite(w)) return false;
            double tol = tolerance(std::max(std::abs(z),std::abs(w)));
            if (std::abs(z-w) > tol) ok = false;
            // A tiny constraint row can hide a macroscopic displacement.
            if (row_scale[i] < 1. && std::abs(z-std::clamp(z,l[i],u[i])) > tol*row_scale[i])
                ok = false;
            if (s.y[i]) a.add(i,s.y[i],aty);
        }
        for (int j = 0; j < n; ++j) {
            double r = grad[j] + q[j] + aty[j];
            if (!std::isfinite(r)) return false;
            double scale = std::max({std::abs(grad[j]),std::abs(aty[j]),std::abs(q[j])});
            if (std::abs(r) > tolerance(scale)) ok = false;
        }
        if (!ok) return false;
        double risk = accumulation_scale*std::max(sx,sy) + detail::norm(q);
        if (risk*std::numeric_limits<double>::epsilon() > opt.abs_tol/16)
            return verify_sensitive(q,l,u,s);
        return true;
    }
    // Sum of nonoverlapping floating-point components (smallest first).
    // Under IEEE round-to-nearest, FMA splits each product and TwoSum splits
    // each addition without losing small cancellation terms. Reject overflow
    // or products whose lowest bit might underflow. Do not use -ffast-math.
    struct Sum {
        Vec parts;
        bool valid = true;
        void term(double x) {
            if (!std::isfinite(x)) { valid = false; return; }
            if (!x || !valid) return;
            size_t count = 0;
            for (double b : parts) {
                double s = x+b;
                if (!std::isfinite(s)) { valid = false; return; }
                double z = s-x;
                double error = (x-(s-z))+(b-z);
                if (!std::isfinite(error)) { valid = false; return; }
                if (error) parts[count++] = error;
                x = s;
            }
            parts.resize(count);
            if (x) parts.push_back(x);
        }
        void add(double x, double y) {
            if (!std::isfinite(x) || !std::isfinite(y)) { valid = false; return; }
            if (!x || !y) return;
            double z = x*y;
            if (!std::isfinite(z) || std::abs(z) < 0x1p-960) { valid = false; return; }
            term(std::fma(x,y,-z));
            term(z);
        }
        bool zero() const { return valid && parts.empty(); }
        bool negative() const { return valid && !parts.empty() && parts.back() < 0; }
        bool positive() const { return valid && !parts.empty() && parts.back() > 0; }
        bool near_zero(double tol) const {
            Sum b = *this;
            b.term(negative() ? tol : -tol);
            return b.valid && (negative() ? !b.negative() : !b.positive());
        }
    };
    // Fall back to expansion arithmetic only for apparently solved,
    // high-dynamic-range inputs. A failed check cannot establish optimality.
    bool verify_sensitive(const Vec& q, const Vec& l, const Vec& u, const Result& s) const {
        double tol = 2*opt.abs_tol;
        std::vector<Sum> stationarity(n);
        for (int i = 0; i < n; ++i) {
            stationarity[i].term(q[i]);
            for (int k = p.ptr[i]; k < p.ptr[i+1]; ++k) {
                int j = p.col[k];
                stationarity[i].add(p.val[k],s.x[j]);
                if (i != j) stationarity[j].add(p.val[k],s.x[i]);
            }
        }
        for (int i = 0; i < m; ++i) {
            Sum z;
            for (int k = a.ptr[i]; k < a.ptr[i+1]; ++k) {
                int j = a.col[k];
                z.add(a.val[k],s.x[j]);
                stationarity[j].add(a.val[k],s.y[i]);
            }
            if (!z.valid) return false;
            if (std::isfinite(l[i])) {
                Sum slack = z;
                slack.term(-l[i]);
                if (!slack.valid || ((slack.negative() || s.y[i] < -tol) && !slack.near_zero(tol))) return false;
            } else if (s.y[i] < -tol) return false;
            if (std::isfinite(u[i])) {
                z.term(-u[i]);
                if (!z.valid || ((z.positive() || s.y[i] > tol) && !z.near_zero(tol))) return false;
            } else if (s.y[i] > tol) return false;
        }
        for (const auto& r : stationarity) if (!r.near_zero(tol)) return false;
        return true;
    }
    template<class Verify>
    static bool ray(Vec& v, Verify verify) {
        double scale = detail::norm(v);
        if (!(scale > 0) || !std::isfinite(scale)) return false;
        for (auto& t : v) t /= scale;
        if (verify()) return true;
        Vec unit = v;
        // Recover e.g. [3,-1], which cannot survive max-norm normalization.
        for (double d = 2; d <= 32; ++d) {
            bool close = true;
            for (size_t j = 0; j < v.size(); ++j) {
                v[j] = std::round(unit[j]*d);
                if (std::abs(unit[j]*d-v[j]) > 1e-6) { close = false; break; }
            }
            if (close && verify()) return true;
        }
        v.clear();
        return false;
    }
    bool primal_ray(Vec& v, const Vec& l, const Vec& u) {
        return ray(v,[&] {
            std::vector<Sum> atv(n);
            Sum cost;
            for (int i = 0; i < m; ++i) if (v[i]) {
                for (int k = a.ptr[i]; k < a.ptr[i+1]; ++k)
                    atv[a.col[k]].add(a.val[k],v[i]);
                cost.add(v[i],v[i] > 0 ? u[i] : l[i]);
            }
            if (!cost.negative()) return false;
            for (const auto& t : atv) if (!t.zero()) return false;
            return true;
        });
    }
    bool dual_ray(Vec& v, const Vec& q, const Vec& l, const Vec& u) {
        return ray(v,[&] {
            Sum cost;
            for (int j = 0; j < n; ++j) cost.add(q[j],v[j]);
            if (!cost.negative()) return false;
            std::vector<Sum> pv(n);
            for (int i = 0; i < n; ++i) {
                for (int k = p.ptr[i]; k < p.ptr[i+1]; ++k) {
                    int j = p.col[k];
                    pv[i].add(p.val[k],v[j]);
                    if (i != j) pv[j].add(p.val[k],v[i]);
                }
            }
            for (const auto& t : pv) if (!t.zero()) return false;
            for (int i = 0; i < m; ++i) {
                Sum z;
                for (int k = a.ptr[i]; k < a.ptr[i+1]; ++k) z.add(a.val[k],v[a.col[k]]);
                if (z.zero()) continue;
                if ((std::isfinite(l[i]) && !z.positive()) ||
                    (std::isfinite(u[i]) && !z.negative())) return false;
            }
            return true;
        });
    }
    void boxes(const Vec& q, const Vec& l, const Vec& u, Result& s) {
        Vec lo(n,-inf), hi(n,inf);
        Ids lower(n,-1), upper(n,-1);
        for (int i = 0; i < m; ++i) {
            int k = a.ptr[i];
            if (k == a.ptr[i+1] || a.val[k] == 0) continue;
            int j = a.col[k];
            double t = a.val[k], left = (t > 0 ? l[i] : u[i])/t, right = (t > 0 ? u[i] : l[i])/t;
            if ((std::isfinite(t > 0 ? l[i] : u[i]) && !std::isfinite(left)) ||
                (std::isfinite(t > 0 ? u[i] : l[i]) && !std::isfinite(right))) {
                s.status = Status::numerical;
                return;
            }
            if (left > lo[j]) { lo[j] = left; lower[j] = i; }
            if (right < hi[j]) { hi[j] = right; upper[j] = i; }
            if (lo[j] > hi[j]) {
                s.certificate.assign(m,0.);
                int b = lower[j], c = upper[j];
                s.certificate[b] = -1. / a.val[a.ptr[b]];
                s.certificate[c] =  1. / a.val[a.ptr[c]];
                s.status = primal_ray(s.certificate,l,u) ? Status::primal_infeasible : Status::numerical;
                return;
            }
        }
        for (int j = 0; j < n; ++j) {
            if (!diag[j] && ((q[j] < 0 && hi[j] == inf) || (q[j] > 0 && lo[j] == -inf))) {
                s.certificate.assign(n,0.);
                s.certificate[j] = q[j] > 0 ? -1 : 1;
                s.status = Status::dual_infeasible;
                return;
            }
            double t = diag[j] ? -q[j]/diag[j] : (q[j] > 0 ? lo[j] : q[j] < 0 ? hi[j] : 0.);
            s.x[j] = std::clamp(t,lo[j],hi[j]);
            double g = diag[j] * s.x[j] + q[j];
            int i = g > 0 ? lower[j] : upper[j];
            if (i >= 0 && s.x[j] == (g > 0 ? lo[j] : hi[j])) s.y[i] = -g / a.val[a.ptr[i]];
        }
        s.status = optimal(q,l,u,s) ? Status::solved : Status::numerical;
    }

    // Infeasible-start predictor/corrector for difficult small QPs. Reduce
    // inequality slacks before factorization, instead of materializing a
    // saddle system with one LDL row per bound. Factor once per pair of
    // affine/centering solves. Everything below uses local scaled copies.
    bool reduced(const Vec& q, const Vec& l, const Vec& u, Result& s, double reg) {
        if (n > 1024) return false;
        Csr h = p, g = a;
        Vec cx = q, sx(n,1.), sr(m,1.), nx(n), nr(m);
        auto power = [](double a) {
            if (!a) return 1.;
            return std::scalbn(1.,std::clamp(-std::ilogb(a)/2,-25,25));
        };
        // Symmetric, dyadic Ruiz equilibration of the primal/dual blocks.
        for (int it = 0; it < 6; ++it) {
            std::fill(nx.begin(),nx.end(),0.);
            std::fill(nr.begin(),nr.end(),0.);
            for (int i = 0; i < n; ++i)
                for (int k = h.ptr[i]; k < h.ptr[i+1]; ++k) {
                    double v = std::abs(h.val[k]);
                    nx[i] = std::max(nx[i],v);
                    nx[h.col[k]] = std::max(nx[h.col[k]],v);
                }
            for (int i = 0; i < m; ++i)
                for (int k = g.ptr[i]; k < g.ptr[i+1]; ++k) {
                    double v = std::abs(g.val[k]);
                    nr[i] = std::max(nr[i],v);
                    nx[g.col[k]] = std::max(nx[g.col[k]],v);
                }
            for (int j = 0; j < n; ++j) sx[j] *= (nx[j] = power(nx[j]));
            for (int i = 0; i < m; ++i) sr[i] *= (nr[i] = power(nr[i]));
            for (int i = 0; i < n; ++i)
                for (int k = h.ptr[i]; k < h.ptr[i+1]; ++k)
                    h.val[k] *= nx[i]*nx[h.col[k]];
            for (int i = 0; i < m; ++i)
                for (int k = g.ptr[i]; k < g.ptr[i+1]; ++k)
                    g.val[k] *= nr[i]*nx[g.col[k]];
        }
        for (int j = 0; j < n; ++j) cx[j] *= sx[j];
        double cost = std::min(1.,power(detail::norm(cx)));
        for (double& t : cx) t *= cost;
        for (double& t : h.val) t *= cost;
        Csr e, base;
        Ids eq, row, first(n);
        Vec sign, bound, b;
        std::iota(first.begin(),first.end(),0);
        for (int j = 0; j < n; ++j)
            if (h.ptr[j] < h.ptr[j+1]) first[j] = h.col[h.ptr[j]];
        for (int i = 0; i < m; ++i) {
            if (l[i] == u[i]) {
                eq.push_back(i);
                b.push_back(l[i]*sr[i]);
                for (int k = g.ptr[i]; k < g.ptr[i+1]; ++k) {
                    e.col.push_back(g.col[k]); e.val.push_back(g.val[k]);
                }
                e.ptr.push_back(static_cast<int>(e.col.size()));
            } else {
                if (std::isfinite(u[i])) { row.push_back(i); sign.push_back(1.); bound.push_back(u[i]*sr[i]); }
                if (std::isfinite(l[i])) { row.push_back(i); sign.push_back(-1.); bound.push_back(-l[i]*sr[i]); }
                for (int k = g.ptr[i]; k < g.ptr[i+1]; ++k) {
                    int j = g.col[k];
                    first[j] = std::min(first[j],g.col[g.ptr[i]]);
                }
            }
        }
        const int ne = e.rows(), ni = static_cast<int>(row.size());
        if (!std::isfinite(detail::norm(bound)) || !std::isfinite(detail::norm(b))) return false;
        Ids all(ne,1);
        Vec neg(ne,reg);
        if (!ni) {
            // Singular or badly scaled equality-only system: no barrier.
            ready = false;
            ++s.factorizations;
            if (!factor.build(h,e,all,reg,neg,opt.max_profile)) return false;
            Vec x(n), y(ne);
            for (int it = 0; it < 8; ++it) {
                for (int j = 0; j < n; ++j) x[j] = -cx[j]+reg*x[j];
                for (int i = 0; i < ne; ++i) y[i] = b[i]-reg*y[i];
                factor.solve(x,y);
                for (int j = 0; j < n; ++j) s.x[j] = x[j]*sx[j];
                std::fill(s.y.begin(),s.y.end(),0.);
                for (int i = 0; i < ne; ++i) s.y[eq[i]] = y[i]*sr[eq[i]]/cost;
                if (optimal(q,l,u,s)) { s.status = Status::solved; return true; }
            }
            return false;
        }
        for (int i = 0; i < n; ++i) {
            for (int j = first[i]; j <= i; ++j) {
                base.col.push_back(j);
                base.val.push_back(0.);
            }
            base.ptr.push_back(static_cast<int>(base.val.size()));
            if (base.val.size() > std::min<size_t>(opt.max_profile,180000)) return false;
            for (int k = h.ptr[i]; k < h.ptr[i+1]; ++k)
                base.val[base.ptr[i]+h.col[k]-first[i]] = h.val[k];
        }
        Csr system = base;
        Vec x(n), y(ne), z(ni,1.), slack(ni), rd(n), rp(ni), re(ne), d(ni);
        Vec dx(n), dy(ne), dz(ni), ds(ni), cross(ni);
        std::fill(slack.begin(),slack.end(),1.);
        auto step = [](const Vec& x, const Vec& dx) {
            double t = 1.;
            for (size_t k = 0; k < x.size(); ++k)
                if (dx[k] < 0.) t = std::min(t,-x[k]/dx[k]);
            return t;
        };
        auto direction = [&](double center) {
            for (int j = 0; j < n; ++j) dx[j] = -rd[j];
            for (int j = 0; j < ne; ++j) dy[j] = -re[j];
            for (int r = 0; r < ni; ++r) {
                double rc = slack[r]*z[r] + cross[r] - center;
                dz[r] = (z[r]*rp[r]-rc)/(slack[r]+reg*z[r]);
                g.add(row[r],-sign[r]*dz[r],dx);
            }
            factor.solve(dx,dy);
            for (int r = 0; r < ni; ++r) {
                double gd = sign[r]*g.dot(row[r],dx);
                dz[r] += d[r]*gd;
                ds[r] = -rp[r]-gd+reg*dz[r];
            }
            return std::isfinite(detail::norm(dx)) && std::isfinite(detail::norm(dy)) &&
                   std::isfinite(detail::norm(ds)) && std::isfinite(detail::norm(dz));
        };
        ready = false;
        for (int it = 0; it < 60; ++it) {
            ++s.interior;
            h.symmetric_product(x,rd);
            for (int j = 0; j < n; ++j) rd[j] += cx[j];
            for (int j = 0; j < ne; ++j) {
                re[j] = e.dot(j,x)-b[j];
                e.add(j,y[j],rd);
            }
            double mu = 0.;
            for (int r = 0; r < ni; ++r) {
                int i = row[r];
                rp[r] = sign[r]*g.dot(i,x)+slack[r]-bound[r];
                g.add(i,sign[r]*z[r],rd);
                mu += z[r]*slack[r];
                d[r] = z[r]/(slack[r]+reg*z[r]);
            }
            if (it > 0) {
                for (int j = 0; j < n; ++j) s.x[j] = x[j]*sx[j];
                std::fill(s.y.begin(),s.y.end(),0.);
                for (int j = 0; j < ne; ++j) s.y[eq[j]] = y[j]*sr[eq[j]]/cost;
                for (int j = 0; j < ni; ++j) s.y[row[j]] += sign[j]*z[j]*sr[row[j]]/cost;
                if (optimal(q,l,u,s)) { s.status = Status::solved; return true; }
            }
            mu /= ni;
            if (!(mu > 0) || !std::isfinite(mu)) return false;
            system.val = base.val;
            for (int r = 0; r < ni; ++r) {
                int i = row[r];
                for (int k = g.ptr[i]; k < g.ptr[i+1]; ++k) {
                    int j = g.col[k];
                    int offset = base.ptr[j]-first[j];
                    double f = d[r]*g.val[k];
                    for (int v = g.ptr[i]; v <= k; ++v)
                        system.val[offset+g.col[v]] += f*g.val[v];
                }
            }
            ++s.factorizations;
            if (!factor.build(system,e,all,reg,neg,opt.max_profile)) return false;
            if (!it) {
                // Start from a constrained least-squares projection. Shift
                // both slack and dual residuals into the positive orthant.
                for (int j = 0; j < n; ++j) x[j] = -cx[j];
                for (int r = 0; r < ni; ++r)
                    g.add(row[r],sign[r]*d[r]*bound[r],x);
                y = b;
                factor.solve(x,y);
                for (int r = 0; r < ni; ++r) {
                    slack[r] = bound[r]-sign[r]*g.dot(row[r],x);
                    z[r] = -slack[r];
                }
                auto shift = [](Vec& v) {
                    double t = *std::min_element(v.begin(),v.end());
                    if (t < 1.) for (double& w : v) w += 1.-t;
                };
                shift(z); shift(slack);
                continue;
            }
            std::fill(cross.begin(),cross.end(),0.);
            if (!direction(0)) return false;
            double ap = step(slack,ds), ad = step(z,dz), affine = 0.;
            for (int j = 0; j < ni; ++j) {
                affine += (slack[j]+ap*ds[j])*(z[j]+ad*dz[j]);
                cross[j] = ds[j]*dz[j];
            }
            double ratio = std::clamp(affine/(ni*mu),0.,1.);
            if (!direction(mu*ratio*ratio*ratio)) return false;
            ap = .9995*step(slack,ds);
            ad = .9995*step(z,dz);
            for (int j = 0; j < n; ++j) x[j] += ap*dx[j];
            for (int j = 0; j < ne; ++j) y[j] += ad*dy[j];
            for (int j = 0; j < ni; ++j) {
                slack[j] += ap*ds[j];
                z[j] += ad*dz[j];
            }
        }
        return false;
    }

    bool interior(const Vec& q, const Vec& l, const Vec& u, Result& s) {
        if (reduced(q,l,u,s,1e-9)) return true;
        // A stalled early factorization can benefit from a larger pivot shift.
        if (s.interior > 0 && s.interior < 30 && !factor.overflow)
            return reduced(q,l,u,s,1e-7);
        return false;
    }

    // Fallback uses all rows. Only report infeasibility with a checked ray.
    void fallback(const Vec& q, const Vec& l, const Vec& u, Result& s) {
        const double sigma = 1e-6;
        Vec inv(m), z(m), x(n), y(m);
        ready = false;
        for (int i = 0; i < m; ++i) {
            inv[i] = l[i] == u[i] ? 0.02 : 1.;
            z[i] = std::clamp(0.,l[i],u[i]);
        }
        ++s.factorizations;
        if (!factor.build(p,a,Ids(m,1),sigma,inv,opt.max_profile)) {
            s.status = factor.overflow ? Status::profile_limit : Status::numerical;
            return;
        }
        for (int k = 1; k <= opt.max_admm; ++k) {
            s.admm = k;
            for (int j = 0; j < n; ++j) s.x[j] = sigma*x[j] - q[j];
            for (int i = 0; i < m; ++i) s.y[i] = z[i] - inv[i]*y[i];
            factor.solve(s.x,s.y);
            for (int j = 0; j < n; ++j) s.x[j] = 1.6*s.x[j] - 0.6*x[j];
            for (int i = 0; i < m; ++i) {
                double w = z[i] + inv[i]*(1.6*s.y[i] - 0.6*y[i]);
                z[i] = std::clamp(w,l[i],u[i]);
                s.y[i] = (w-z[i])/inv[i];
            }
            if (k % 10 == 0 || k == opt.max_admm) {
                if (optimal(q,l,u,s)) { s.status = Status::solved; return; }
                if (k % 50 == 0) {
                    Vec v(m);
                    for (int i = 0; i < m; ++i) v[i] = s.y[i]-y[i];
                    if (primal_ray(v,l,u)) {
                        s.status = Status::primal_infeasible; s.certificate = std::move(v); return;
                    }
                    v.resize(n);
                    for (int j = 0; j < n; ++j) v[j] = s.x[j]-x[j];
                    if (dual_ray(v,q,l,u)) {
                        s.status = Status::dual_infeasible; s.certificate = std::move(v); return;
                    }
                }
            }
            x = s.x; y = s.y;
        }
        s.status = Status::limit;
    }

public:
    Solver(const Csr& P, const Csr& A, Options o = {}) : p(P), a(A), opt(o) {
        if (P.ptr.size() < 2 || A.ptr.empty() ||
            P.ptr.size()+A.ptr.size() >= static_cast<size_t>(std::numeric_limits<int>::max()) ||
            !std::isfinite(o.abs_tol) || !std::isfinite(o.rel_tol) ||
            o.abs_tol <= 0 || o.rel_tol < 0 || o.max_admm < 1 || o.max_newton < 0)
            throw std::invalid_argument("invalid dimensions or settings");
        n = p.rows(); m = a.rows();
        p.validate(n,true); a.validate(n,false);
        // Bound dot-product growth for both primal and stationarity checks.
        Ids degree(n,1);
        double width = 1;
        for (int i = 0; i < n; ++i)
            for (int k = p.ptr[i]; k < p.ptr[i+1]; ++k) {
                ++degree[i];
                if (p.col[k] != i) ++degree[p.col[k]];
            }
        for (int j : a.col) ++degree[j];
        for (int i = 0; i < m; ++i)
            width = std::max(width,double(a.ptr[i+1]-a.ptr[i]));
        for (int d : degree) width = std::max(width,double(d));
        accumulation_scale = width*width*std::max(detail::norm(p.val),detail::norm(a.val));
        diag.assign(n,0.);
        for (int j = 0; j < n; ++j) for (int k = p.ptr[j]; k < p.ptr[j+1]; ++k) {
            if (p.col[k] != j) separable = false;
            else diag[j] = p.val[k];
        }
        row_scale.resize(m);
        for (int i = 0; i < m; ++i) {
            if (a.ptr[i+1]-a.ptr[i] > 1) separable = false;
            for (int k = a.ptr[i]; k < a.ptr[i+1]; ++k)
                row_scale[i] = std::max(row_scale[i],std::abs(a.val[k]));
            if (!row_scale[i]) zero_rows.push_back(i);
        }
        grad.resize(n); aty.resize(n); ax.resize(m);
        active.assign(m,0);
    }

    // Warm starts reuse a working set and its factor while q or bounds change.
    Result solve(const Vec& q, const Vec& l, const Vec& u) {
        if (q.size() != size_t(n) || l.size() != size_t(m) || u.size() != size_t(m) ||
            !std::isfinite(detail::norm(q))) throw std::invalid_argument("bad vectors");
        for (int i = 0; i < m; ++i)
            if (!(l[i] <= u[i]) || l[i] == inf || u[i] == -inf)
                throw std::invalid_argument("invalid bounds");
        Result s;
        s.x.resize(n); s.y.resize(m);
        for (int i : zero_rows) if (l[i] > 0 || u[i] < 0) {
            s.certificate.assign(m,0.);
            s.certificate[i] = l[i] > 0 ? -1 : 1;
            s.status = Status::primal_infeasible;
            return s;
        }
        if (separable) { boxes(q,l,u,s); return s; }
        for (int i = 0; i < m; ++i) {
            if (l[i] == u[i]) active[i] = 2;
            else if (!ready || active[i] == 2 || (active[i] == 1 && u[i] == inf) ||
                     (active[i] == -1 && l[i] == -inf)) active[i] = 0;
        }
        constexpr double delta = 1e-7;
        if (opt.max_newton && m > 4LL*n && interior(q,l,u,s)) return s;
        int unchanged = 0;
        for (int step = 1; step <= opt.max_newton; ++step) {
            s.newton = step;
            if (!ready || active != cached) {
                ++s.factorizations;
                ready = factor.build(p,a,active,delta,Vec(m,delta),opt.max_profile);
                if (!ready) break;
                cached = active;
            }
            for (int j = 0; j < n; ++j) s.x[j] = -q[j] + delta*s.x[j];
            for (int i = 0; i < m; ++i) if (active[i])
                s.y[i] = (active[i] == 1 ? u[i] : l[i]) - delta*s.y[i];
            factor.solve(s.x,s.y);
            if (optimal(q,l,u,s)) { s.status = Status::solved; return s; }
            for (int i = 0; i < m; ++i) if (active[i] != 2) {
                double z = ax[i] + s.y[i];
                active[i] = z > u[i] ? 1 : z < l[i] ? -1 : 0;
            }
            unchanged = active == cached ? unchanged+1 : 0;
            if (unchanged >= 3) break;
        }
        if (opt.max_newton && m <= 4LL*n && interior(q,l,u,s)) return s;
        fallback(q,l,u,s);
        return s;
    }
};
} // namespace xqp
