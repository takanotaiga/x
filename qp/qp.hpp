// xqp: dependency-free convex QP solver. See README for the input contract.
#pragma once
#include <algorithm>
#include <bit>
#include <cstdint>
#include <functional>
#include <cmath>
#include <cstddef>
#include <limits>
#include <iterator>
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
    bool project_updates = false; // opt-in sparse working-set continuation
    bool accelerate_cold=false;
};
struct Result {
    Status status = Status::limit;
    Vec x, y, certificate;
    int newton = 0, admm = 0, factorizations = 0, interior = 0, sweeps = 0, krylov = 0;
    bool pin_attempted = false, pin_solved = false;
    bool predicted = false;
    int band_iterations = 0; // subset of the interior iterations
    int projected_steps = 0;
    bool projected_solved = false;
    int split_steps=0,split_resets=0;
    bool split_solved=false;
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
    // Structural LDL. The reach of the original lower row in the elimination
    // tree gives exactly the earlier pivots touched by its triangular solve.
    // Store that reach and the transposed list once per sparsity pattern.
    struct Compact {
        Ids source, ptr, reach, start, rows, end;
        Vec inv, val;

        bool analyze(const Csr& p, const Csr& a, const Ids& xm, const Ids& ym,
                     int r, size_t budget) {
            if (size_t(r) > budget) return false;
            source.resize(r);
            for (int j = 0; j < p.rows(); ++j) source[xm[j]] = j;
            for (int j = 0; j < a.rows(); ++j) if (ym[j] >= 0) source[ym[j]] = ~j;
            Ids parent(r,-1), mark(r,-1);
            start.assign(r+1,0);
            ptr.assign(r+1,0);
            reach.clear();
            auto room = std::min(budget-size_t(r),size_t(std::numeric_limits<int>::max()-1));
            for (int i = 0; i < r; ++i) {
                int id = source[i];
                const Csr& input = id >= 0 ? p : a;
                int t = id >= 0 ? id : ~id;
                mark[i] = i;
                for (int k = input.ptr[t]; k < input.ptr[t+1]; ++k) {
                    int j = xm[input.col[k]];
                    size_t begin = reach.size();
                    while (mark[j] != i) {
                        if (reach.size() >= room) return false;
                        mark[j] = i;
                        reach.push_back(j);
                        ++start[j+1];
                        if (parent[j] < 0) parent[j] = i;
                        j = parent[j];
                    }
                    std::reverse(reach.begin()+begin,reach.end());
                }
                std::reverse(reach.begin()+ptr[i],reach.end());
                ptr[i+1] = static_cast<int>(reach.size());
            }
            for (int i = 0; i < r; ++i) start[i+1] += start[i];
            rows.resize(reach.size());
            val.resize(reach.size());
            inv.resize(r);
            return true;
        }
        bool factorize(const Csr& p, const Csr& a, const Ids& xm, Vec& w,
                       double shift, const Vec& penalty) {
            const int r = static_cast<int>(source.size());
            w.assign(r,0.);
            end = start;
            for (int i = 0; i < r; ++i) {
                int id = source[i];
                const Csr& input = id >= 0 ? p : a;
                int t = id >= 0 ? id : ~id;
                w[i] = id >= 0 ? shift : -penalty[t];
                for (int k = input.ptr[t]; k < input.ptr[t+1]; ++k)
                    w[xm[input.col[k]]] += input.val[k];
                double d = w[i];
                for (int pos = ptr[i]; pos < ptr[i+1]; ++pos) {
                    int j = reach[pos];
                    double z = w[j];
                    w[j] = 0.;
                    int until = end[j];
                    for (int k = start[j]; k < until; ++k) w[rows[k]] -= val[k]*z;
                    double lij = z*inv[j];
                    d -= z*lij;
                    rows[until] = i;
                    val[until] = lij;
                    ++end[j];
                }
                w[i] = 0.;
                if (!std::isfinite(d) || !d || !std::isfinite(1./d)) return false;
                inv[i] = 1./d;
            }
            return true;
        }
        void apply(Vec& v) const {
            int r = static_cast<int>(inv.size());
            for (int i = 0; i < r; ++i) {
                double t = v[i];
                for (int k = start[i]; k < start[i+1]; ++k) v[rows[k]] -= val[k]*t;
            }
            for (int i = r-1; i >= 0; --i) {
                double t = v[i]*inv[i];
                for (int k = start[i]; k < start[i+1]; ++k) t -= val[k]*v[rows[k]];
                v[i] = t;
            }
        }
    } compact;
    bool compressed = false;
    bool overflow = false;
    double& at(int i, int j) { return data[off[i] + (j - first[i])]; }

    bool build(const Csr& p, const Csr& a, const Ids& active,
               double shift, const Vec& penalty_inv, size_t budget, bool same_pattern = false) {
        const int n = p.rows(), m = a.rows();
        if (same_pattern && compressed)
            return compact.factorize(p,a,xmap,scratch,shift,penalty_inv);
        compressed = false;
        size_t nnz = p.val.size()+n;
        Ids head(n, -1), next(m);
        for (int i = m-1; i >= 0; --i) if (active[i]) {
            int j = a.ptr[i] == a.ptr[i+1] ? 0 : a.col[a.ptr[i+1]-1];
            next[i] = head[j];
            head[j] = i;
            nnz += a.ptr[i+1]-a.ptr[i]+1;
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
            if (width > budget - off[i]) { overflow = true; break; }
            off[i+1] = off[i] + width;
        }
        if (overflow || (off.back() > 5*nnz && off.back() > size_t(r)*20)) {
            if (!compact.analyze(p,a,xmap,ymap,r,budget)) { overflow = true; return false; }
            overflow = false;
            compressed = true;
            return compact.factorize(p,a,xmap,scratch,shift,penalty_inv);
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
                int k = std::max(first[i],first[j]);
                if (j-k >= 16) {
                    double a0=0, a1=0, a2=0, a3=0;
                    for (; k < j-3; k+=4) {
                        a0 += scratch[k]*at(j,k);
                        a1 += scratch[k+1]*at(j,k+1);
                        a2 += scratch[k+2]*at(j,k+2);
                        a3 += scratch[k+3]*at(j,k+3);
                    }
                    v -= (a0+a1)+(a2+a3);
                }
                for (; k < j; ++k) v -= scratch[k]*at(j,k);
                scratch[j] = v;
                at(i,j) = v * at(j,j);
                d -= v * at(i,j);
            }
            if (!std::isfinite(d) || !d || !std::isfinite(1. / d)) return false;
            at(i,i) = 1. / d;
        }
        return true;
    }
    void solve(Vec& x, Vec& y) {
        const int r = static_cast<int>(first.size());
        for (size_t i = 0; i < x.size(); ++i) scratch[xmap[i]] = x[i];
        for (size_t i = 0; i < y.size(); ++i) if (ymap[i] >= 0) scratch[ymap[i]] = y[i];
        if (compressed) {
            compact.apply(scratch);
        } else {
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
    std::vector<std::pair<int,int>> copies;
    bool indexed = false;
    bool diagonal = true, separable = true, ready = false, direct_ready = false;
    double accumulation_scale = 0;
    // Save only the last verified solution, in internal coordinates.
    Vec last_x,last_y,last_q,last_l,last_u;
    bool history=false, reuse=false, local_history=false;
    void remember(const Vec& q,const Vec& l,const Vec& u,const Result& s) {
        if (n+m>65536) return;
        last_q=q; last_l=l; last_u=u; last_x=s.x; last_y=s.y;
        history=true;
    }
    bool nearby(const Vec& q,const Vec& l,const Vec& u) const {
        auto close=[](double v,double old) {
            if (v==old) return true;
            return std::isfinite(v) && std::isfinite(old) &&
                   std::abs(v-old)<=.25*(1.+std::abs(old));
        };
        for (int j=0; j<n; ++j) if (!close(q[j],last_q[j])) return false;
        for (int i=0; i<m; ++i) {
            if ((l[i]==u[i])!=(last_l[i]==last_u[i])) return false;
            if (!close(l[i],last_l[i]) || !close(u[i],last_u[i])) return false;
        }
        return true;
    }

    // Warm continuation for locally sparse, nonseparable interval QPs
    // which needed a generic barrier solve on the preceding call.
    void retain_local(const Vec& q,const Vec& l,const Vec& u,const Result& s) {
        if (!opt.project_updates || n<64 || n+m>65536 || m<n/2 || m>4*n ||
            diagonal || !tau.empty() || !arcs.empty() || dense.eligible || iterative ||
            p.val.size()>16*size_t(n) || a.val.size()>20*size_t(n)) return;
        size_t span=0;
        for (int i=0; i<n; ++i) {
            if (!(diag[i]>1e-8 && diag[i]<1e8)) return;
            span+=i-p.col[p.ptr[i]];
        }
        for (int i=0; i<m; ++i) {
            int b=a.ptr[i],e=a.ptr[i+1];
            if (b==e || e-b>12 || !(row_scale[i]>1e-8 && row_scale[i]<1e8) ||
                l[i]==u[i] || !std::isfinite(l[i]) || !std::isfinite(u[i])) return;
            span+=a.col[e-1]-a.col[b];
        }
        if (span>64*size_t(n)) return;
        remember(q,l,u,s);
        local_history=true;
    }
    bool project(const Vec& q,const Vec& l,const Vec& u,Result& s) {
        // IPM duals are generally not exactly zero on inactive rows.
        // Reproject against the PREVIOUS interval before guessing signs.
        Ids face(m);
        constexpr double shift=1e-10;
        Vec penalty(m,shift);
        for (int i=0; i<m; ++i) {
            double v=a.dot(i,last_x)+last_y[i];
            face[i]=v>last_u[i] ? 1 : v<last_l[i] ? -1 : 0;
        }
        // This work uses a local face vector, not active or cached.
        // The caller has no valid factor here and refactors on rejection.
        const size_t budget=std::min(opt.max_profile,96*size_t(n));
        s.predicted=true;
        for (int it=0; it<std::min(opt.max_newton,8); ++it) {
            ++s.projected_steps;
            ++s.factorizations;
            if (!factor.build(p,a,face,shift,penalty,budget)) return false;
            for (int j=0; j<n; ++j) s.x[j]=-q[j]+shift*last_x[j];
            for (int i=0; i<m; ++i) if (face[i])
                s.y[i]=(face[i]>0 ? u[i] : l[i])-shift*last_y[i];
            factor.solve(s.x,s.y);
            if (optimal(q,l,u,s)) {
                s.status=Status::solved;
                s.projected_solved=true;
                return true;
            }
            if (!std::isfinite(detail::norm(s.x)) || !std::isfinite(detail::norm(s.y))) return false;
            bool changed=false;
            for (int i=0; i<m; ++i) {
                int next=face[i];
                if (next) {
                    if (next*s.y[i]<0.) next=0;
                } else {
                    next=ax[i]>u[i] ? 1 : ax[i]<l[i] ? -1 : 0;
                }
                changed|=face[i]!=next;
                face[i]=next;
            }
            if (!changed) break;
        }
        return false;
    }

    // Optional minimum-degree peeling of the primal interaction graph.
    // A constraint hyperedge is expanded only if short; long dense borders
    // stay in the actual matrix, just not the inexpensive ordering model.
    Ids perm; // old index -> new; empty means identity
    void order() {
        if (n < 96 || n > 250000 || p.val.size()+a.val.size() > size_t(n)*48) return;
        constexpr int cap = 20;
        size_t span = 0, edges = p.val.size();
        for (int i = 0; i < n; ++i)
            if (p.ptr[i] < p.ptr[i+1]) span += i-p.col[p.ptr[i]];
        for (int i = 0; i < m; ++i) {
            int w = a.ptr[i+1]-a.ptr[i];
            if (w >= 2 && w <= cap) {
                span += a.col[a.ptr[i+1]-1]-a.col[a.ptr[i]];
                edges += w*(w-1)/2;
            }
        }
        if (span < 24*size_t(n+m) || edges > size_t(n)*48) return;
        std::vector<Ids> graph(n), bucket(cap+1);
        auto link = [&](int i, int j) {
            if (i == j) return;
            graph[i].push_back(j);
            graph[j].push_back(i);
        };
        for (int i = 0; i < n; ++i)
            for (int k = p.ptr[i]; k < p.ptr[i+1]; ++k) link(i,p.col[k]);
        for (int i = 0; i < m; ++i) if (a.ptr[i+1]-a.ptr[i] <= cap)
            for (int k = a.ptr[i]; k < a.ptr[i+1]; ++k)
                for (int j = a.ptr[i]; j < k; ++j) link(a.col[k],a.col[j]);
        size_t old_cost = 0;
        for (int i = n-1; i >= 0; --i) {
            auto& bag = graph[i];
            std::sort(bag.begin(),bag.end());
            bag.erase(std::unique(bag.begin(),bag.end()),bag.end());
            if (bag.size() <= cap) bucket[bag.size()].push_back(i);
            for (int j : bag) if (i > j) old_cost += i-j;
        }
        Ids pos(n,-1), merged;
        merged.reserve(2*cap);
        int count = 0;
        // Per eliminated vertex at most cap lists of size cap are merged.
        // High-degree vertices form a deferred core, so stars stay linear.
        for (;;) {
            int d = 0;
            while (d <= cap && bucket[d].empty()) ++d;
            if (d > cap) break;
            int i = bucket[d].back();
            bucket[d].pop_back();
            auto& bag = graph[i];
            if (pos[i] >= 0 || int(bag.size()) != d) continue;
            pos[i] = count++;
            for (int j : bag) if (graph[j].size() <= cap) {
                auto& other = graph[j];
                merged.clear();
                std::set_union(other.begin(),other.end(),bag.begin(),bag.end(),std::back_inserter(merged));
                other.clear();
                for (int v : merged) if (v != i && v != j) other.push_back(v);
                if (other.size() <= cap) bucket[other.size()].push_back(j);
            }
        }
        // A bounded-degree order is useful even with long spans when the
        // omitted core contains late high-degree hub variables.
        if (count < n/3) return;
        for (int i = 0; i < n; ++i) if (pos[i] < 0) pos[i] = count++;
        size_t new_cost = 0;
        for (int i = 0; i < n; ++i)
            for (int k = p.ptr[i]; k < p.ptr[i+1]; ++k)
                new_cost += std::abs(pos[i]-pos[p.col[k]]);
        for (int i = 0; i < m; ++i) if (a.ptr[i+1]-a.ptr[i] <= cap)
            for (int k = a.ptr[i]; k < a.ptr[i+1]; ++k)
                for (int j = a.ptr[i]; j < k; ++j)
                    new_cost += std::abs(pos[a.col[j]]-pos[a.col[k]]);
        if (new_cost > old_cost*3 && old_cost) return;
        perm = std::move(pos);
        // Reconstruct the lower triangle; the later endpoint may change.
        Csr h;
        h.ptr.resize(n+1);
        for (int i = 0; i < n; ++i)
            for (int k = p.ptr[i]; k < p.ptr[i+1]; ++k)
                ++h.ptr[1+std::max(perm[i],perm[p.col[k]])];
        for (int i = 0; i < n; ++i) h.ptr[i+1] += h.ptr[i];
        Ids next = h.ptr;
        h.col.resize(p.col.size()); h.val.resize(p.val.size());
        for (int i = 0; i < n; ++i)
            for (int k = p.ptr[i]; k < p.ptr[i+1]; ++k) {
                int j = perm[p.col[k]], idx = next[std::max(perm[i],j)]++;
                h.col[idx] = std::min(perm[i],j);
                h.val[idx] = p.val[k];
            }
        p = std::move(h);
        for (auto& j : a.col) j = perm[j];
        std::vector<std::pair<int,double>> entries;
        for (Csr* mat : {&p,&a}) {
            for (int i = 0; i < mat->rows(); ++i) {
                int start = mat->ptr[i], stop = mat->ptr[i+1];
                if (std::is_sorted(mat->col.begin()+start,mat->col.begin()+stop)) continue;
                entries.clear();
                for (int k = start; k < stop; ++k) entries.emplace_back(mat->col[k],mat->val[k]);
                std::sort(entries.begin(),entries.end());
                for (int k = start; k < stop; ++k) {
                    mat->col[k] = entries[k-start].first;
                    mat->val[k] = entries[k-start].second;
                }
            }
        }
    }

    // A matching of independent two-variable quadratic blocks with one
    // interval per block has no fill to reduce. For SPD blocks, project the
    // unconstrained minimizer onto each strip in its own Hessian metric.
    struct Block { double ii, ij, jj, wi, wj, inv; };
    std::vector<Block> blocks;
    bool matching() {
        if (2LL*m != n || a.val.size() != size_t(n) || p.val.size() > size_t(n+m)) return false;
        Ids used(n,0);
        std::vector<Block> pieces;
        pieces.reserve(m);
        for (int r = 0; r < m; ++r) {
            int k = a.ptr[r];
            if (a.ptr[r+1]-k != 2) return false;
            int i = a.col[k], j = a.col[k+1];
            if (used[i]++ || used[j]++) return false;
            int di = p.ptr[i+1]-1, dj = p.ptr[j+1]-1;
            if (di != p.ptr[i] || p.col[di] != i || dj < p.ptr[j] || p.col[dj] != j) return false;
            if (dj > p.ptr[j] && (dj != p.ptr[j]+1 || p.col[dj-1] != i)) return false;
            double hii = p.val[di], hjj = p.val[dj], hij = dj == p.ptr[j] ? 0. : p.val[dj-1];
            double det = hii*hjj-hij*hij;
            if (!(det > 1e-8*hii*hjj) || !std::isfinite(det)) return false;
            Block t{hjj/det,-hij/det,hii/det,0.,0.,0.};
            double b = a.val[k], c = a.val[k+1];
            t.wi = t.ii*b+t.ij*c;
            t.wj = t.ij*b+t.jj*c;
            double d = b*t.wi+c*t.wj;
            if (!(d > 0) || !std::isfinite(d) || !std::isfinite(1./d)) return false;
            t.inv = 1./d;
            pieces.push_back(t);
        }
        blocks.swap(pieces);
        return true;
    }
    bool strips(const Vec& q,const Vec& l,const Vec& u,Result& s) {
        for (int r = 0; r < m; ++r) {
            const Block& t = blocks[r];
            int k = a.ptr[r], i = a.col[k], j = a.col[k+1];
            double xi = -t.ii*q[i]-t.ij*q[j], xj = -t.ij*q[i]-t.jj*q[j];
            double z = a.val[k]*xi+a.val[k+1]*xj;
            double y = (z-std::clamp(z,l[r],u[r]))*t.inv;
            s.x[i] = xi-t.wi*y;
            s.x[j] = xj-t.wj*y;
            s.y[r] = y;
        }
        if (!optimal(q,l,u,s)) return false;
        s.status = Status::solved;
        return true;
    }

    // For a contractive box system, a projected forward sweep can avoid
    // both the ordering and the repeated active-face refactorizations.
    Ids box_row;
    bool select_sweep() {
        if (m != n || n < 64 || a.val.size() != size_t(n) ||
            p.val.size() < 2*size_t(n) || p.val.size() > 16*size_t(n)) return false;
        Ids rows(n,-1);
        Vec boundary(n);
        for (int i = 0; i < n; ++i) {
            if (a.ptr[i] != i || a.ptr[i+1] != i+1 || !a.val[i] || rows[a.col[i]] >= 0) return false;
            rows[a.col[i]] = i;
            int d = p.ptr[i+1]-1;
            if (d < p.ptr[i] || p.col[d] != i || !(p.val[d] > 0)) return false;
            for (int k = p.ptr[i]; k < d; ++k) {
                boundary[i] += std::abs(p.val[k]);
                boundary[p.col[k]] += std::abs(p.val[k]);
            }
        }
        for (int i = 0; i < n; ++i)
            if (boundary[i] >= .8*p.val[p.ptr[i+1]-1]) return false;
        box_row.swap(rows);
        return true;
    }
    bool sweep(const Vec& q,const Vec& l,const Vec& u,Result& s) {
        Vec lo(n),hi(n),pending(n);
        for (int i = 0; i < n; ++i) {
            int r = box_row[i];
            double c = a.val[r];
            lo[i] = (c > 0 ? l[r] : u[r])/c;
            hi[i] = (c > 0 ? u[r] : l[r])/c;
            if (!std::isfinite(lo[i]) && std::isfinite(c > 0 ? l[r] : u[r])) return false;
            if (!std::isfinite(hi[i]) && std::isfinite(c > 0 ? u[r] : l[r])) return false;
            s.x[i] = std::clamp(-q[i]/diag[i],lo[i],hi[i]);
        }
        for (int step = 0; step < 64; ++step) {
            ++s.sweeps;
            std::copy(q.begin(),q.end(),pending.begin());
            for (int i = 0; i < n; ++i)
                for (int k = p.ptr[i]; k < p.ptr[i+1]-1; ++k)
                    pending[p.col[k]] += p.val[k]*s.x[i];
            double err = 0.;
            for (int i = 0; i < n; ++i) {
                double g = pending[i];
                for (int k = p.ptr[i]; k < p.ptr[i+1]-1; ++k) g += p.val[k]*s.x[p.col[k]];
                double next = std::clamp(-g/diag[i],lo[i],hi[i]);
                err = std::max(err,diag[i]*std::abs(next-s.x[i]));
                s.x[i] = next;
                int r = box_row[i];
                s.y[r] = -(g+diag[i]*next)/a.val[r];
            }
            if ((err < opt.abs_tol || step == 63) && optimal(q,l,u,s)) {
                s.status = Status::solved; return true;
            }
        }
        return false;
    }

    // Nonlocal multi-term rows: identify a face by scaled primal/dual
    // projections. Correct its saddle equations by short-recurrence MINRES.
    // There is no augmented Hessian or symbolic product here.
    Vec tau, sigma, left, right;
    struct Coupling { int i,j; double c; };
    std::vector<Coupling> couplings;
    void transform(const Vec& x,Vec& y) const {
        for (int i = 0; i < n; ++i) y[i] = left[i]*x[i];
        for (auto [i,j,c] : couplings) {
            y[i] += c*x[j];
            y[j] += c*x[i];
        }
    }
    bool general_candidate() const {
        if (n < 192 || m < n/2 || m > 6LL*n || p.val.size() > 12*size_t(n) ||
            a.val.size() > 20*size_t(n) || a.val.size() < 2*size_t(m)) return false;
        size_t span = 0;
        for (int i = 0; i < m; ++i) {
            int width = a.ptr[i+1]-a.ptr[i];
            if (!width || width > 24) return false;
            if (width >= 3) span += a.col[a.ptr[i+1]-1]-a.col[a.ptr[i]];
        }
        if (span < 24*size_t(n)) return false;
        if (p.val.size() <= size_t(n)) return p.val.empty();
        size_t hspan = 0;
        for (int i = 0; i < n; ++i) if (p.ptr[i+1] > p.ptr[i])
            hspan += i-p.col[p.ptr[i]];
        return hspan > 12*size_t(n);
    }

    void prepare_general() {
        tau.resize(n); sigma.resize(m); left.resize(n); right.resize(m);
        for (int i = 0; i < n; ++i)
            for (int k = p.ptr[i]; k < p.ptr[i+1]; ++k) {
                double h = .55*std::abs(p.val[k]);
                tau[i] += h;
                if (p.col[k]!=i) tau[p.col[k]] += h;
            }
        for (int i = 0; i < m; ++i)
            for (int k = a.ptr[i]; k < a.ptr[i+1]; ++k) {
                double z = std::abs(a.val[k]);
                tau[a.col[k]] += z;
                sigma[i] += z;
            }
        for (int j = 0; j < n; ++j) {
            if (!(tau[j] > 0.)) { tau.clear(); return; }
            left[j] = 1./std::sqrt(std::max(diag[j],.25*tau[j]));
            tau[j] = .95/tau[j];
            if (!std::isfinite(left[j]) || !std::isfinite(tau[j])) { tau.clear(); return; }
        }
        // Congruence scaling for disjoint semidefinite Hessian pairs.
        // Boost the near-null direction while retaining positive curvature.
        Vec norms(n);
        for (int i=0; i<n; ++i) norms[i] = left[i]*left[i];
        if (!p.val.empty() && p.val.size() <= 2*size_t(n)) {
            Ids degree(n,0);
            for (int i=0; i<n; ++i)
                for (int k=p.ptr[i]; k<p.ptr[i+1]; ++k) if (i!=p.col[k]) {
                    ++degree[i]; ++degree[p.col[k]];
                }
            for (int i=0; i<n; ++i) if (degree[i]==1) {
                int k=p.ptr[i];
                if (k==p.ptr[i+1] || p.col[k]==i) continue;
                int j=p.col[k];
                if (degree[j]!=1 || !(diag[i]>0.) || !(diag[j]>0.)) continue;
                double b=p.val[k], det=diag[i]*diag[j]-b*b;
                if (!(std::abs(det)<1e-6*diag[i]*diag[j])) continue;
                double total=diag[i]+diag[j], s=1./std::sqrt(total), t=16*s;
                if (!(s>0.) || !std::isfinite(t)) continue;
                double mix=(s-t)*b/total;
                left[i]=(s*diag[i]+t*diag[j])/total;
                left[j]=(s*diag[j]+t*diag[i])/total;
                couplings.push_back({i,j,mix});
                norms[i]=left[i]*left[i]+mix*mix;
                norms[j]=left[j]*left[j]+mix*mix;
            }
        }
        for (int i = 0; i < m; ++i) {
            sigma[i] = .95/sigma[i];
            double d = 0.;
            for (int k = a.ptr[i]; k < a.ptr[i+1]; ++k) {
                d += a.val[k]*a.val[k]*norms[a.col[k]];
            }
            right[i] = 1./std::sqrt(d);
            if (!(right[i]>0.) || !std::isfinite(right[i]) || !std::isfinite(sigma[i])) {
                tau.clear(); return;
            }
        }
    }

    bool minres(const Vec& q,const Vec& l,const Vec& u,Result& s) {
        Ids work, pins;
        work.reserve(m);
        // Singleton active rows pin a coordinate. In a diagonal change
        // of basis they can be eliminated before the Krylov correction.
        if (couplings.empty()) {
            for (int t=0; t<m; ++t) if (active[t] && a.ptr[t+1]-a.ptr[t]==1) {
                if (pins.empty()) pins.assign(n,-1);
                int k = a.ptr[t], j = a.col[k];
                if (pins[j]>=0 || !a.val[k]) continue;
                pins[j] = t;
                s.x[j] = (active[t]==1 ? u[t] : l[t])/a.val[k];
                s.y[t] = 0.;
            }
        }
        p.symmetric_product(s.x,grad);
        for (int i = 0; i < m; ++i) {
            if (active[i]) {
                if (!pins.empty() && pins[a.col[a.ptr[i]]]==i) continue;
                a.add(i,s.y[i],grad);
                work.push_back(i);
            } else s.y[i] = 0.;
        }
        int nb = int(work.size()), r = n+nb;
        Vec v(r), previous(r), residual(r), w0(r), w1(r), dx(r), primal(n);
        for (int j = 0; j < n; ++j) primal[j] = -(q[j]+grad[j]);
        transform(primal,v);
        if (!pins.empty())
            for (int j=0; j<n; ++j) if (pins[j]>=0) v[j] = 0.;
        Vec dual_metric(nb);
        for (int k=0; k<nb; ++k) {
            int i = work[k];
            dual_metric[k] = right[i];
            if (!pins.empty()) {
                double d = 0.;
                for (int t=a.ptr[i]; t<a.ptr[i+1]; ++t) if (pins[a.col[t]]<0) {
                    double h = a.val[t]*left[a.col[t]];
                    d += h*h;
                }
                if (d>0.) dual_metric[k] = 1./std::sqrt(d);
            }
        }
        double scale = 1., norm2 = 0.;
        for (int j = 0; j < n; ++j) {
            scale = std::min(scale,left[j]);
            norm2 += v[j]*v[j];
        }
        for (int k = 0; k < nb; ++k) {
            int i = work[k];
            double target = active[i]==1 ? u[i] : l[i];
            v[n+k] = dual_metric[k]*(target-a.dot(i,s.x));
            scale = std::min(scale,dual_metric[k]);
            norm2 += v[n+k]*v[n+k];
        }
        double initial = std::sqrt(norm2), eta = initial;
        if (!std::isfinite(initial)) return false;
        auto recover = [&]() {
            if (pins.empty()) return;
            p.symmetric_product(s.x,grad);
            for (int i : work) a.add(i,s.y[i],grad);
            for (int j=0; j<n; ++j) if (pins[j]>=0) {
                int t = pins[j];
                s.y[t] = -(grad[j]+q[j])/a.val[a.ptr[t]];
            }
        };
        if (!initial) { recover(); return true; }
        for (double& t : v) t /= initial;
        double c0 = 1., s0 = 0., c1 = 1., s1 = 0., beta = 0.;
        int ceiling = s.sweeps >= 200 ? 3072 : s.sweeps >= 80 ? 576 : 224;
        if (reuse && m>=2LL*n && s.sweeps<=760 && couplings.empty())
            ceiling=std::min(ceiling,512);
        if (!couplings.empty() && s.sweeps >= 512)
            ceiling = s.sweeps >= 2000 ? 16384 : 8192;
        for (int it = 0; it < std::min(6LL*r,static_cast<long long>(ceiling)); ++it) {
            ++s.krylov;
            transform(v,primal);
            p.symmetric_product(primal,grad);
            for (int k = 0; k < nb; ++k) {
                int i = work[k];
                a.add(i,dual_metric[k]*v[n+k],grad);
                residual[n+k] = dual_metric[k]*a.dot(i,primal)-beta*previous[n+k];
            }
            transform(grad,residual);
            if (!pins.empty())
                for (int j=0; j<n; ++j) if (pins[j]>=0) residual[j] = 0.;
            for (int j = 0; j < n; ++j) residual[j] -= beta*previous[j];
            double alpha = 0.;
            for (int j = 0; j < r; ++j) alpha += v[j]*residual[j];
            double b2 = 0.;
            for (int j = 0; j < r; ++j) {
                residual[j] -= alpha*v[j];
                b2 += residual[j]*residual[j];
            }
            // Apply the preceding two Givens rotations to the new column
            // of the tridiagonal pencil, then eliminate its subdiagonal.
            double bnext = std::sqrt(b2);
            double off2 = s0*beta, off1 = c1*c0*beta+s1*alpha;
            double pivot = c1*alpha-s1*c0*beta;
            double rho = std::hypot(pivot,bnext);
            if (!(rho>0.) || !std::isfinite(rho)) return false;
            c0 = c1; s0 = s1;
            c1 = pivot/rho; s1 = bnext/rho;
            double phi = c1*eta;
            eta *= -s1;
            for (int j = 0; j < r; ++j) {
                w0[j] = (v[j]-off1*w1[j]-off2*w0[j])/rho;
                dx[j] += w0[j]*phi;
            }
            if (std::abs(eta) <= .1*opt.abs_tol*scale || !bnext) break;
            w0.swap(w1);
            previous.swap(v);
            beta = bnext;
            for (int j = 0; j < r; ++j) v[j] = residual[j]/beta;
        }
        transform(dx,primal);
        for (int j = 0; j < n; ++j) s.x[j] += primal[j];
        for (int k = 0; k < nb; ++k) s.y[work[k]] += dual_metric[k]*dx[n+k];
        recover();
        return std::isfinite(detail::norm(s.x)) && std::isfinite(detail::norm(s.y));
    }

    bool general(const Vec& q,const Vec& l,const Vec& u,Result& s) {
        Vec x(n),y(m),bar(n);
        if (reuse) { s.predicted=true; x=last_x; y=last_y; }
        for (int warmup : {24,64,160,512,1536,3072,6144}) {
            if (warmup>1536 && (p.val.empty() || !couplings.empty())) break;
            if ((p.val.empty() || !couplings.empty()) && warmup<=64) continue;
            double boost = reuse && warmup<=512 && m>=2LL*n ? 4. : 1.;
            for (int k = 0; k < warmup; ++k) {
                ++s.sweeps;
                p.symmetric_product(x,grad);
                for (int t = 0; t < m; ++t) if (y[t]) a.add(t,y[t],grad);
                for (int i = 0; i < n; ++i) {
                    double diff = tau[i]/boost*(grad[i]+q[i]);
                    x[i] -= diff;
                    bar[i] = x[i]-diff;
                }
                for (int t = 0; t < m; ++t) {
                    double step = sigma[t]*boost;
                    double v = a.dot(t,bar)+y[t]/step;
                    y[t] = step*(v-std::clamp(v,l[t],u[t]));
                }
            }
            s.x = x; s.y = y;
            if (optimal(q,l,u,s)) { s.status = Status::solved; return true; }
            for (int t = 0; t < m; ++t)
                active[t] = l[t]==u[t] ? 2 : y[t]>0 ? 1 : y[t]<0 ? -1 : 0;
            // Many competing faces can make a premature correction
            // inconsistent. Spend the budget on identification first.
            bool crowded = !p.val.empty() && couplings.empty() &&
                    std::count_if(active.begin(),active.end(),[](int z){return z!=0;})>3LL*n/4;
            if (crowded && warmup<=160) {
                if (!reuse) continue;
                double error=0.;
                for (int i=0; i<m; ++i) error=std::max(error,
                        std::abs(ax[i]-std::clamp(ax[i]+y[i],l[i],u[i])));
                if (error>.0005) continue;
            }
            int count = crowded ? 2 : p.val.empty() ? 2 : warmup==24 ? 3 : 4;
            for (int attempt = 0; attempt < count && s.newton < opt.max_newton; ++attempt) {
                ++s.newton;
                if (!minres(q,l,u,s)) break;
                if (detail::norm(s.x)>1e3*(1+detail::norm(x))) break;
                if (optimal(q,l,u,s)) { s.status = Status::solved; return true; }
                bool changed = false;
                for (int t = 0; t < m; ++t) if (active[t]!=2) {
                    int next_face = active[t];
                    if (next_face) {
                        if (s.y[t]*next_face < -.25*opt.abs_tol) next_face = 0;
                    } else {
                        next_face = ax[t]>u[t]+.25*opt.abs_tol ? 1 :
                                    ax[t]<l[t]-.25*opt.abs_tol ? -1 : 0;
                    }
                    changed |= next_face != active[t];
                    active[t] = next_face;
                }
                if (!changed && s.sweeps>=200 && !attempt) {
                    // Restart on the true residual for one refinement if
                    // the face is unchanged and the KKT mismatch is small.
                    double error = 0.;
                    for (int j=0;j<n;++j)
                        error = std::max(error,std::abs(grad[j]+q[j]+aty[j]));
                    for (int t=0;t<m;++t) {
                        double proj = std::clamp(ax[t]+s.y[t],l[t],u[t]);
                        error = std::max(error,std::abs(ax[t]-proj));
                    }
                    if (error < 1024*opt.abs_tol) continue;
                }
                if (!changed || !couplings.empty() || p.val.empty()) break;
            }
            if (s.newton >= opt.max_newton) break;
        }
        return false;
    }

    // Difference constraints and signed boxes: an active face fixes offsets
    // along each connected component. Eliminate these equalities explicitly,
    // solve in the quotient space and recover multipliers by tree balance.
    struct Arc { int i,j; double c; };
    std::vector<Arc> arcs;
    Vec primal_step, dual_step;

    bool forest_candidate() const {
        if (n < 128 || m < n || m > 16LL*n || m > 16000000 ||
            a.val.size() > 2*size_t(m) || p.val.size() > 10*size_t(n)) return false;
        size_t span = 0;
        for (int i = 0; i < n; ++i) {
            int k = p.ptr[i+1]-1;
            if (k < p.ptr[i] || p.col[k] != i || !(p.val[k] > 0.)) return false;
            span += i-p.col[p.ptr[i]];
        }
        for (int r = 0; r < m; ++r) {
            int k = a.ptr[r], w = a.ptr[r+1]-k;
            if (w < 1 || w > 2 || !a.val[k] || (w==2 && a.val[k]!=-a.val[k+1])) return false;
            if (w==2) span += a.col[k+1]-a.col[k];
        }
        return span >= 12*size_t(n);
    }
    void prepare_forest() {
        arcs.resize(m);
        primal_step.assign(n+1,0.);
        dual_step.resize(m);
        for (int i = 0; i < n; ++i)
            for (int k = p.ptr[i]; k < p.ptr[i+1]; ++k) {
                double v = .55*std::abs(p.val[k]);
                primal_step[i] += v;
                if (p.col[k] != i) primal_step[p.col[k]] += v;
            }
        for (int r = 0; r < m; ++r) {
            int k = a.ptr[r];
            int i = a.col[k], j = a.ptr[r+1]-k == 1 ? n : a.col[k+1];
            double c = a.val[k];
            arcs[r] = {i,j,c};
            primal_step[i] += std::abs(c);
            primal_step[j] += std::abs(c);
            if (diagonal) dual_step[r] = 1./(c*c*(1./diag[i]+(j==n ? 0. : 1./diag[j])));
            else dual_step[r] = .95/((j==n ? 1. : 2.)*std::abs(c));
        }
        for (int i = 0; i < n; ++i) primal_step[i] = .95/primal_step[i];
        auto bad = [](double v){ return !(v>0.) || !std::isfinite(v); };
        if (std::any_of(dual_step.begin(),dual_step.end(),bad) ||
            std::any_of(primal_step.begin(),primal_step.begin()+n,bad)) arcs.clear();
    }

    bool forest(const Vec& q,const Vec& l,const Vec& u,Result& s) {
        // The sentinel n is a fixed coordinate of value zero. Singleton
        // constraints are ordinary arcs to this vertex.
        Ids head(n+1), next(2*m), parent(n+1), comp(n+1), queue;
        queue.reserve(n+1);
        Vec offset(n+1), mass(n+1), r(n+1), z(n+1), d(n+1), w(n+1), x(n+1), y(m), bar(n+1);
        std::vector<Arc> edges;
        edges.reserve(p.val.size());
        if (diagonal)
            for (int i = 0; i < n; ++i) x[i] = -q[i]/diag[i];
        else if (reuse) {
            s.predicted=true;
            std::copy(last_x.begin(),last_x.end(),x.begin());
            y=last_y;
        }
        auto identify = [&]() {
            ++s.sweeps;
            double boost = reuse && s.sweeps < 450 ? 4. : 1.;
            if (!diagonal) {
                p.symmetric_product(x,grad);
                for (int t = 0; t < m; ++t) if (y[t]) {
                    auto [i,j,c] = arcs[t];
                    grad[i] += c*y[t];
                    if (j < n) grad[j] -= c*y[t];
                }
                for (int i = 0; i < n; ++i) {
                    double diff = (primal_step[i]/boost)*(grad[i]+q[i]);
                    x[i] -= diff;
                    bar[i] = x[i]-diff;
                }
            }
            for (int t = 0; t < m; ++t) {
                auto [i,j,c] = arcs[t];
                const Vec& v = diagonal ? x : bar;
                double rate = dual_step[t]*boost;
                double b = c*(v[i]-v[j])+y[t]/rate;
                double value = rate*(b-std::clamp(b,l[t],u[t]));
                if (diagonal && value != y[t]) {
                    double delta = c*(value-y[t]);
                    x[i] -= delta/diag[i];
                    if (j < n) x[j] += delta/diag[j];
                }
                y[t] = value;
            }
        };
        auto fit = [&]() {
            ++s.newton;
            std::fill(head.begin(),head.end(),-1);
            for (int t = 0; t < m; ++t) if (active[t]) {
                auto [i,j,c] = arcs[t];
                next[2*t] = head[i]; head[i] = 2*t;
                next[2*t+1] = head[j]; head[j] = 2*t+1;
            }
            queue.clear();
            std::fill(comp.begin(),comp.end(),-1);
            int count = 0;
            // Breadth first, starting at the anchored component. Record
            // tree edges; non-tree edges still participate in the KKT check.
            for (int root = n; root >= 0; --root) if (comp[root] < 0) {
                int pos = int(queue.size());
                queue.push_back(root);
                comp[root] = count++;
                parent[root] = -1;
                offset[root] = 0;
                for (; pos < int(queue.size()); ++pos) {
                    int i = queue[pos];
                    for (int h = head[i]; h >= 0; h = next[h]) {
                        int t = h/2;
                        const Arc& e = arcs[t];
                        int j = h%2 ? e.i : e.j;
                        if (comp[j] >= 0) continue;
                        double b = active[t] == 1 ? u[t] : l[t];
                        offset[j] = offset[i]+(h%2 ? b : -b)/e.c;
                        comp[j] = comp[i];
                        parent[j] = h;
                        queue.push_back(j);
                    }
                }
            }
            // E maps a component displacement to every vertex in it. Form
            // E' P E as diagonal and edge terms, without materializing E.
            p.symmetric_product(offset,grad);
            std::fill_n(r.begin(),count,0.);
            std::fill_n(mass.begin(),count,0.);
            edges.clear();
            for (int i = 0; i < n; ++i) {
                int a0 = comp[i];
                if (!a0) continue;
                r[a0] -= grad[i]+q[i];
                mass[a0] += diag[i];
                for (int k = p.ptr[i]; k < p.ptr[i+1]-1; ++k) {
                    int a1 = comp[p.col[k]];
                    if (a1 == a0) mass[a0] += 2*p.val[k];
                    else if (a1) edges.push_back({a0,a1,p.val[k]});
                }
            }
            z[0] = 0.;
            double rz = 0.;
            for (int a0 = 1; a0 < count; ++a0) {
                if (!(mass[a0] > 0.)) return false;
                mass[a0] = 1./mass[a0];
                d[a0] = mass[a0]*r[a0];
                rz += d[a0]*r[a0];
                z[a0] = edges.empty() ? d[a0] : 0.;
            }
            if (!edges.empty()) {
                Vec main_diag(count);
                for (int k = 1; k < count; ++k) main_diag[k] = 1./mass[k];
                for (int pass = 0; pass < 128 && rz > 0; ++pass) {
                    ++s.krylov;
                    for (int k = 1; k < count; ++k) w[k] = main_diag[k]*d[k];
                    for (auto [i,j,c] : edges) {
                        w[i] += c*d[j];
                        w[j] += c*d[i];
                    }
                    double den = 0.;
                    for (int k = 1; k < count; ++k) den += d[k]*w[k];
                    if (!(den > 0.) || !std::isfinite(den)) return false;
                    double alpha = rz/den, err = 0., nr = 0.;
                    for (int k = 1; k < count; ++k) {
                        z[k] += alpha*d[k];
                        r[k] -= alpha*w[k];
                        err = std::max(err,std::abs(r[k]));
                        nr += r[k]*r[k]*mass[k];
                    }
                    if (err < .25*opt.abs_tol) break;
                    double beta = nr/rz;
                    for (int k = 1; k < count; ++k) d[k] = r[k]*mass[k]+beta*d[k];
                    rz = nr;
                }
            }
            for (int i = 0; i < n; ++i) s.x[i] = offset[i]+z[comp[i]];
            p.symmetric_product(s.x,grad);
            for (int i = 0; i < n; ++i) grad[i] += q[i];
            std::fill(s.y.begin(),s.y.end(),0.);
            if (!diagonal && (s.sweeps>=256 || reuse)) {
                // Retain cycle flows on the estimated face. A zero
                // non-tree flow can force wrong signs on tree edges.
                // Balance only the remaining stationarity discrepancy.
                for (int i=0; i<m; ++i) if (active[i] && y[i]) {
                    s.y[i] = y[i];
                    a.add(i,y[i],grad);
                }
            }
            for (auto it = queue.rbegin(); it != queue.rend(); ++it) {
                int i = *it, h = parent[i];
                if (h < 0) continue;
                const Arc& e = arcs[h/2];
                int j = h%2 ? e.j : e.i;
                s.y[h/2] += (h%2 ? -grad[i] : grad[i])/e.c;
                if (j < n) grad[j] += grad[i];
            }
            return true;
        };
        for (int warmup : {diagonal ? 2 : 14, diagonal ? 6 : 32, diagonal ? 16 : 80,
                           256,768,2048,4096}) {
            if (diagonal && warmup>16) break;
            for (int k = 0; k < warmup; ++k) identify();
            if (warmup>=768) {
                std::copy_n(x.begin(),n,s.x.begin());
                s.y = y;
                if (optimal(q,l,u,s)) { s.status = Status::solved; return true; }
            }
            for (int t = 0; t < m; ++t)
                active[t] = l[t]==u[t] ? 2 : y[t]>0 ? 1 : y[t]<0 ? -1 : 0;
            bool crowded = !diagonal &&
                    std::count_if(active.begin(),active.end(),[](int z){return z!=0;})>3LL*n/5;
            int attempts = crowded ? (reuse && warmup<=80 ? 2 : 1) : 4;
            for (int attempt = 0; attempt < attempts && s.newton < opt.max_newton; ++attempt) {
                if (!fit()) break;
                if (optimal(q,l,u,s)) { s.status = Status::solved; return true; }
                bool changed = false;
                for (int t = 0; t < m; ++t) if (active[t]!=2) {
                    int next_face = active[t];
                    if (next_face) {
                        if (s.y[t]*next_face < -.25*opt.abs_tol) next_face = 0;
                    } else {
                        next_face = ax[t]>u[t]+.25*opt.abs_tol ? 1 :
                                    ax[t]<l[t]-.25*opt.abs_tol ? -1 : 0;
                    }
                    changed |= next_face != active[t];
                    active[t] = next_face;
                }
                if (!changed) break;
            }
            if (s.newton >= opt.max_newton) break;
        }
        return false;
    }

    // SPD dense blocks: B=R'R; transform active rows through R only when
    // first needed. Each classification then factors just its Schur block.
    // Upper triangular factors store reciprocal diagonal entries.
    struct Dense {
        bool eligible = false, initialized = false;
        Vec r, rows, gram, small;
        Ids seen, used, previous;

        static double inner(const double* x,const double* y,int n) {
            double s0=0,s1=0,s2=0,s3=0;
            int k = 0;
            for (; k < n-3; k+=4) {
                s0 += x[k]*y[k]; s1 += x[k+1]*y[k+1];
                s2 += x[k+2]*y[k+2]; s3 += x[k+3]*y[k+3];
            }
            double v = (s0+s1)+(s2+s3);
            for (; k < n; ++k) v += x[k]*y[k];
            return v;
        }
        static bool factor(Vec& a,int dim) {
            // Four adjacent pivots share the same trailing update.
            for (int k = 0; k < dim; k+=4) {
                int end = std::min(k+4,dim);
                for (int i = k; i < end; ++i) {
                    double* t = a.data()+i*dim;
                    for (int j = k; j < i; ++j) {
                        const double* rj = a.data()+j*dim;
                        double c = rj[i];
                        for (int col = i; col < dim; ++col) t[col] -= c*rj[col];
                    }
                    if (!(t[i] > 0.) || !std::isfinite(t[i])) return false;
                    double inv = t[i] = 1./std::sqrt(t[i]);
                    for (int col = i+1; col < dim; ++col) t[col] *= inv;
                }
                if (end == dim) break;
                const double *a0 = a.data()+k*dim, *a1 = a0+dim, *a2 = a1+dim, *a3 = a2+dim;
                for (int i = end; i < dim; ++i) {
                    double *t = a.data()+i*dim;
                    double x0=a0[i], x1=a1[i], x2=a2[i], x3=a3[i];
                    for (int j = i; j < dim; ++j)
                        t[j] -= (x0*a0[j]+x1*a1[j])+(x2*a2[j]+x3*a3[j]);
                }
            }
            return true;
        }
        static void forward(const Vec& a,double *x,int dim) {
            int k = 0;
            for (; k < dim-3; k+=4) {
                const double *a0 = a.data()+k*dim, *a1 = a0+dim, *a2 = a1+dim, *a3 = a2+dim;
                double x0 = x[k] *= a0[k];
                double x1 = x[k+1] = (x[k+1]-x0*a0[k+1])*a1[k+1];
                double x2 = x[k+2] = (x[k+2]-x0*a0[k+2]-x1*a1[k+2])*a2[k+2];
                double x3 = x[k+3] = (x[k+3]-x0*a0[k+3]-x1*a1[k+3]-x2*a2[k+3])*a3[k+3];
                if (x0 || x1 || x2 || x3)
                    for (int j = k+4; j < dim; ++j)
                        x[j] -= (x0*a0[j]+x1*a1[j])+(x2*a2[j]+x3*a3[j]);
            }
            for (; k < dim; ++k) {
                const double* t = a.data()+k*dim;
                x[k] *= t[k];
                for (int j = k+1; j < dim; ++j) x[j] -= x[k]*t[j];
            }
        }
        static void backward(const Vec& a,Vec& x,int dim) {
            for (int i = dim-1; i >= 0; --i) {
                const double* t = a.data()+i*dim;
                x[i] = (x[i]-inner(t+i+1,x.data()+i+1,dim-i-1))*t[i];
            }
        }
        void select(int n,int m,const Csr& p,const Csr& a,size_t budget,bool diagonal) {
            if (n < 48 || n > 3072 || m > 2*n) return;
            if (p.val.size() < size_t(n)*n/4 &&
                !(diagonal && m >= 8 && a.val.size() >= size_t(n)*m/2)) return;
            size_t count = size_t(n)*m + 2*size_t(m)*m + (diagonal ? n : n*n);
            if (count <= budget) eligible = true;
        }
        bool build(const Csr& p,int n,int m,bool diagonal,const Vec& diag) {
            if (diagonal) {
                r.resize(n);
                for (int i = 0; i < n; ++i) {
                    if (!(diag[i] > 0)) return false;
                    r[i] = 1./std::sqrt(diag[i]);
                }
            } else {
                r.assign(n*n,0.);
                for (int i = 0; i < n; ++i)
                    for (int k = p.ptr[i]; k < p.ptr[i+1]; ++k)
                        r[p.col[k]*n+i] = p.val[k];
                if (!factor(r,n)) return false;
            }
            rows.resize(n*m);
            gram.resize(m*m);
            seen.assign(m,0);
            initialized = true;
            return true;
        }
    } dense;

    // Cold interval splitting. Eliminate the multipliers once, then
    // extrapolate the residual of the fixed-point map in row space.
    bool first_call=true;
    bool splitting(const Vec& q,const Vec& l,const Vec& u,Result& s) {
        if (n<48 || n>8192 || m<n/2 || m>4*n || diagonal ||
            a.val.size()>300000 || p.val.size()>300000) return false;
        bool wide=p.val.size()>=size_t(n)*n/4 || a.val.size()>=size_t(n)*m/3;
        if (wide && n>384) return false;
        if (!wide && (a.val.size()>16*size_t(n) || p.val.size()>16*size_t(n))) return false;
        size_t terms=0;
        Vec rho(m);
        for (int i=0; i<m; ++i) {
            if (!std::isfinite(l[i]) || !std::isfinite(u[i]) || l[i]==u[i]) return false;
            int count=a.ptr[i+1]-a.ptr[i];
            if (!count || (!wide && count>12)) return false;
            terms+=size_t(count)*(count+1)/2;
            if (terms>24000000) return false;
            double d=0.;
            for (int k=a.ptr[i]; k<a.ptr[i+1]; ++k) d+=a.val[k]*a.val[k];
            if (!(d>=1e-12 && d<=1e12)) return false;
            rho[i]=1./d;
        }
        Ids pos(n);
        std::iota(pos.begin(),pos.end(),0);
        auto bandwidth=[&]() {
            int w=0;
            for (const Csr* mat : {&p,&a}) {
                for (int j=0; j<mat->rows(); ++j) {
                    int lo=n,hi=-1;
                    for (int k=mat->ptr[j]; k<mat->ptr[j+1]; ++k) {
                        int t=pos[mat->col[k]]; lo=std::min(lo,t); hi=std::max(hi,t);
                    }
                    if (mat==&p) { lo=std::min(lo,pos[j]); hi=std::max(hi,pos[j]); }
                    w=std::max(w,hi-lo);
                }
            }
            return w;
        };
        int w=wide ? n-1 : bandwidth();
        if (!wide && w>24) {
            // BFS on the variable/constraint graph. Visit one incidence
            // list per row; never expand all pairs in a wide row.
            Ids head(n,-1),next,endpoint,queue;
            auto link=[&](int i,int j) {
                next.push_back(head[i]); endpoint.push_back(j); head[i]=int(next.size())-1;
            };
            for (int i=0; i<n; ++i)
                for (int k=p.ptr[i]; k<p.ptr[i+1]; ++k) if (p.col[k]!=i) {
                    link(i,p.col[k]); link(p.col[k],i);
                }
            for (int i=0; i<m; ++i)
                for (int k=a.ptr[i]; k<a.ptr[i+1]; ++k) link(a.col[k],n+i);
            auto order=[&](int first) {
                Ids seen(m);
                queue.clear();
                pos.assign(n,-1);
                auto add=[&](int i) {
                    if (pos[i]<0) { pos[i]=int(queue.size()); queue.push_back(i); }
                };
                size_t tail=0;
                for (int j=-1; j<n; ++j) {
                    add(j==-1 ? first : j);
                    while (tail<queue.size()) {
                        int i=queue[tail++];
                        for (int t=head[i]; t>=0; t=next[t]) {
                            int k=endpoint[t];
                            if (k<n) { add(k); continue; }
                            k-=n;
                            if (seen[k]) continue;
                            seen[k]=1;
                            for (int v=a.ptr[k]; v<a.ptr[k+1]; ++v) add(a.col[v]);
                        }
                    }
                }
            };
            order(0);
            order(queue.back());
            w=bandwidth();
            if (w>64) {
                if (n>192) return false;
                wide=true; w=n-1; std::iota(pos.begin(),pos.end(),0);
            }
        }
        const int stride=w+1;
        size_t entries=size_t(n)*stride;
        if (entries>opt.max_profile || entries>1200000) return false;
        Vec h(entries),rows(wide ? size_t(m)*n : 0);
        auto at=[&](int i,int j)->double& {
            if (i>j) std::swap(i,j);
            return h[i*stride+(wide ? j : j-i)];
        };
        for (int i=0; i<n; ++i) {
            at(pos[i],pos[i])=1e-10;
            for (int k=p.ptr[i]; k<p.ptr[i+1]; ++k) at(pos[i],pos[p.col[k]])+=p.val[k];
        }
        for (int i=0; i<m; ++i) {
            if (wide) {
                double* row=rows.data()+i*n;
                for (int k=a.ptr[i]; k<a.ptr[i+1]; ++k) row[a.col[k]]=a.val[k];
                for (int j=0; j<n; ++j) if (row[j]) {
                    double f=rho[i]*row[j];
                    double* d=h.data()+j*n;
                    for (int k=j; k<n; ++k) d[k]+=f*row[k];
                }
            } else {
                for (int k=a.ptr[i]; k<a.ptr[i+1]; ++k) {
                    double d=a.val[k]*rho[i];
                    for (int j=a.ptr[i]; j<=k; ++j)
                        at(pos[a.col[k]],pos[a.col[j]])+=d*a.val[j];
                }
            }
        }
        ++s.factorizations;
        if (wide) {
            if (!Dense::factor(h,n)) return false;
        } else for (int j=0; j<n; ++j) {
            double* d=h.data()+j*stride;
            if (!(d[0]>0.) || !std::isfinite(d[0])) return false;
            d[0]=1./std::sqrt(d[0]);
            int len=std::min(n-j,stride);
            for (int k=1; k<len; ++k) d[k]*=d[0];
            for (int k=1; k<len; ++k) {
                double* r=d+k*stride;
                for (int i=k; i<len; ++i) r[i-k]-=d[i]*d[k];
            }
        }
        auto inverse=[&](Vec& r) {
            if (wide) {
                Dense::forward(h,r.data(),n);
                Dense::backward(h,r,n);
                return;
            }
            for (int j=0; j<n; ++j) {
                const double* d=h.data()+j*stride;
                double t=r[j]*=d[0];
                for (int i=1; i<std::min(n-j,stride); ++i) r[j+i]-=d[i]*t;
            }
            for (int j=n-1; j>=0; --j) {
                const double* d=h.data()+j*stride;
                double t=r[j];
                for (int i=1; i<std::min(n-j,stride); ++i) t-=d[i]*r[j+i];
                r[j]=t*d[0];
            }
        };
        constexpr int depth=6;
        Vec t(m),z(m),rhs(n),res(m),pic(m),prev_r(m),prev_pic(m);
        Vec basis(m*depth),image(m*depth);
        auto dot=[&](const double* x,const double* y){return Dense::inner(x,y,m);};
        int rank=0;
        double anchor=inf;
        for (int step=0; step<std::min(opt.max_admm,240); ++step) {
            ++s.split_steps;
            for (int j=0; j<n; ++j) rhs[pos[j]]=-q[j];
            for (int i=0; i<m; ++i) {
                z[i]=std::clamp(t[i],l[i],u[i]);
                double f=rho[i]*(2*z[i]-t[i]);
                if (wide) {
                    const double* row=rows.data()+i*n;
                    for (int j=0; j<n; ++j) rhs[j]+=row[j]*f;
                } else {
                    for (int k=a.ptr[i]; k<a.ptr[i+1]; ++k)
                        rhs[pos[a.col[k]]]+=a.val[k]*f;
                }
            }
            inverse(rhs);
            for (int j=0; j<n; ++j) s.x[j]=rhs[pos[j]];
            double error=0.;
            for (int i=0; i<m; ++i) {
                double ax=wide ? Dense::inner(rows.data()+i*n,rhs.data(),n) : a.dot(i,s.x);
                res[i]=ax-z[i];
                pic[i]=t[i]+1.6*res[i];
                error+=res[i]*res[i];
            }
            if (!std::isfinite(error)) return false;
            if (error<=opt.abs_tol*opt.abs_tol*.01) {
                for (int i=0; i<m; ++i) s.y[i]=rho[i]*(t[i]-z[i]);
                if (optimal(q,l,u,s)) {
                    s.status=Status::solved; s.split_solved=true;
                    return true;
                }
            }
            if (error>anchor*2.25) {
                t=prev_pic;
                rank=0;
                anchor=inf;
                ++s.split_resets;
                continue;
            }
            if (rank==depth) rank=0;
            if (anchor!=inf) {
                double* v=basis.data()+rank*m;
                double* y=image.data()+rank*m;
                for (int i=0; i<m; ++i) { v[i]=res[i]-prev_r[i]; y[i]=pic[i]-prev_pic[i]; }
                for (int j=0; j<rank; ++j) {
                    const double* b=basis.data()+j*m;
                    const double* d=image.data()+j*m;
                    double alpha=dot(v,b);
                    for (int i=0; i<m; ++i) { v[i]-=alpha*b[i]; y[i]-=alpha*d[i]; }
                }
                double vv=dot(v,v),yy=dot(y,y);
                if (vv>1e-12*anchor && yy<1e8*vv) {
                    double beta=1./std::sqrt(vv);
                    for (int i=0; i<m; ++i) { v[i]*=beta; y[i]*=beta; }
                    ++rank;
                }
            }
            t=pic;
            for (int j=0; j<rank; ++j) {
                const double* b=basis.data()+j*m;
                const double* d=image.data()+j*m;
                double alpha=dot(res.data(),b);
                for (int i=0; i<m; ++i) t[i]-=alpha*d[i];
            }
            anchor=error; prev_r.swap(res); prev_pic.swap(pic);
        }
        return false;
    }

    // Dense SPD model with enough signed singleton rows to expose a
    // much smaller free subproblem. The projected sweeps predict a face;
    // solve that face in original coordinates before trusting it.
    bool pinned(const Vec& q,const Vec& l,const Vec& u,Result& s) {
        if (n<48 || n>1536 || m<=n || m>n+n/2 || diagonal ||
            size_t(n)*n*3>opt.max_profile) return false;
        Ids box(n,-1),extra;
        Vec lo(n),hi(n),x(n),y(m),bar(n),step(n),sigma(m);
        for (int i=0; i<m; ++i) {
            int k=a.ptr[i], width=a.ptr[i+1]-k;
            if (!width) return false;
            if (width!=1) { extra.push_back(i); continue; }
            int j=a.col[k];
            double c=a.val[k];
            if (box[j]!=-1 || !(std::abs(c)>=1e-8 && std::abs(c)<=1e8)) return false;
            box[j]=i;
            double b=l[i]/c, d=u[i]/c;
            if ((std::isfinite(l[i]) && !std::isfinite(b)) ||
                (std::isfinite(u[i]) && !std::isfinite(d)) ||
                (l[i]!=0. && !b) || (u[i]!=0. && !d)) return false;
            lo[j]=std::min(b,d);
            hi[j]=std::max(b,d);
            x[j]=std::clamp(0.,lo[j],hi[j]);
        }
        if (int(extra.size())!=m-n) return false;
        if (dense.initialized) return false;
        s.pin_attempted=true;
        Vec h(size_t(n)*n);
        for (int i=0; i<n; ++i) {
            if (!(diag[i]>=1e-8 && diag[i]<=1e8)) return false;
            for (int k=p.ptr[i]; k<p.ptr[i+1]; ++k) {
                int j=p.col[k];
                h[i*n+j]=h[j*n+i]=p.val[k];
            }
            step[i]=diag[i];
        }
        for (int i:extra) {
            double total=0.;
            for (int k=a.ptr[i]; k<a.ptr[i+1]; ++k) {
                double v=std::abs(a.val[k]);
                total+=v; step[a.col[k]]+=v;
            }
            if (!(total>=1e-8 && total<=1e8)) return false;
            sigma[i]=.95/total;
        }
        for (double& v:step) v=1./v;
        p.symmetric_product(x,grad);
        for (int j=0; j<n; ++j) grad[j]+=q[j];
        auto predict = [&] {
            ++s.sweeps;
            for (int j=0; j<n; ++j) {
                double z=std::clamp(x[j]-step[j]*grad[j],lo[j],hi[j]);
                double diff=z-x[j];
                if (diff) {
                    const double* col=h.data()+j*n;
                    for (int i=0; i<n; ++i) grad[i]+=diff*col[i];
                }
                x[j]=z;
                bar[j]=z+diff;
            }
            for (int i:extra) {
                double mass=0.;
                for (int k=a.ptr[i]; k<a.ptr[i+1]; ++k) {
                    int j=a.col[k];
                    if (x[j]>lo[j] && x[j]<hi[j]) mass+=std::abs(a.val[k]);
                }
                double rate=std::max(sigma[i],std::min(16*sigma[i],.7/std::max(1.,mass)));
                double z=a.dot(i,bar)+y[i]/rate;
                double next=rate*(z-std::clamp(z,l[i],u[i]));
                if (next!=y[i]) a.add(i,next-y[i],grad);
                y[i]=next;
            }
        };
        auto fit = [&] {
            ++s.newton;
            s.x=x; s.y.assign(m,0.);
            Ids free,index(n,-1),act;
            for (int i=0; i<n; ++i) if (x[i]>lo[i] && x[i]<hi[i]) {
                index[i]=int(free.size()); free.push_back(i); s.x[i]=0.;
            }
            int r=int(free.size());
            if (4*r>3*n) return false;
            Vec R(r*r),base(r),rows,b;
            for (int i=0; i<r; ++i) {
                int v=free[i];
                base[i]=-q[v]-Dense::inner(h.data()+v*n,s.x.data(),n);
                for (int j=i; j<r; ++j) R[i*r+j]=h[v*n+free[j]];
            }
            if (r) {
                ++s.factorizations;
                if (!Dense::factor(R,r)) return false;
                Dense::forward(R,base.data(),r);
            }
            for (int i:extra) if (y[i] || l[i]==u[i]) {
                int start=int(rows.size());
                rows.resize(start+r);
                bool any=false;
                for (int k=a.ptr[i]; k<a.ptr[i+1]; ++k) {
                    int v=index[a.col[k]];
                    if (v>=0 && a.val[k]) { rows[start+v]=a.val[k]; any=true; }
                }
                if (!any) { rows.resize(start); s.y[i]=y[i]; continue; }
                act.push_back(i);
                if (int(act.size())>r) return false;
                double* w=rows.data()+start;
                Dense::forward(R,w,r);
                double target=y[i]>0 ? u[i] : l[i];
                b.push_back(Dense::inner(base.data(),w,r)+a.dot(i,s.x)-target);
            }
            int k=int(act.size());
            if (k) {
                Vec S(k*k);
                for (int i=0; i<k; ++i)
                    for (int j=i; j<k; ++j)
                        S[i*k+j]=Dense::inner(rows.data()+i*r,rows.data()+j*r,r);
                // Dependent restricted rows can have many valid duals.
                // On late attempts center a small proximal shift at
                // the multiplier estimate; verify unshifted KKT below.
                if (s.sweeps>=128) for (int i=0; i<k; ++i) {
                    S[i*k+i]+=1e-10;
                    b[i]+=1e-10*y[act[i]];
                }
                ++s.factorizations;
                if (!Dense::factor(S,k)) return false;
                Dense::forward(S,b.data(),k);
                Dense::backward(S,b,k);
                for (int i=0; i<k; ++i) {
                    s.y[act[i]]=b[i];
                    for (int j=0; j<r; ++j) base[j]-=rows[i*r+j]*b[i];
                }
            }
            if (r) Dense::backward(R,base,r);
            for (int j=0; j<r; ++j) s.x[free[j]]=base[j];
            Vec residual(n);
            p.symmetric_product(s.x,residual);
            for (int i:extra) if (s.y[i]) a.add(i,s.y[i],residual);
            for (int j=0; j<n; ++j) if (index[j]<0) {
                int t=box[j];
                s.y[t]=-(q[j]+residual[j])/a.val[a.ptr[t]];
            }
            return true;
        };
        for (int count : {4,12,32,96,256,512,1024}) {
            if (s.newton>=opt.max_newton) break;
            for (int it=0; it<count; ++it) predict();
            if (!std::isfinite(detail::norm(x)) || !std::isfinite(detail::norm(y))) break;
            if (count==4) {
                int free=0;
                for (int i=0; i<n; ++i) free+=x[i]>lo[i] && x[i]<hi[i];
                if (4*free>3*n) break;
            }
            if (!fit()) continue;
            if (optimal(q,l,u,s)) {
                s.pin_solved=true; s.status=Status::solved; return true;
            }
            p.symmetric_product(x,grad);
            for (int i:extra) if (y[i]) a.add(i,y[i],grad);
            for (int j=0; j<n; ++j) grad[j]+=q[j];
        }
        return false;
    }

    bool condensed(const Vec& q,const Vec& l,const Vec& u,Result& s) {
        if (!dense.initialized) {
            ++s.factorizations;
            if (!dense.build(p,n,m,diagonal,diag)) {
                dense.eligible = false;
                return false;
            }
        }
        auto project = [&](double *v) {
            if (diagonal) {
                for (int i = 0; i < n; ++i) v[i] *= dense.r[i];
            } else Dense::forward(dense.r,v,n);
        };
        Vec base(n), rhs;
        for (int i = 0; i < n; ++i) base[i] = -q[i];
        project(base.data());
        auto materialize = [&](int i) {
            double* v = dense.rows.data()+i*n;
            if (!dense.seen[i]) {
                for (int k = a.ptr[i]; k < a.ptr[i+1]; ++k) v[a.col[k]] = a.val[k];
                project(v);
                dense.used.push_back(i);
                for (int j : dense.used) {
                    double g = Dense::inner(v,dense.rows.data()+j*n,n);
                    dense.gram[i*m+j] = dense.gram[j*m+i] = g;
                }
                dense.seen[i] = 1;
            }
            return v;
        };
        // A large simultaneous insertion can make B R^-1 rank deficient.
        // Predict the active rows by dual Gauss-Seidel in the whitened
        // primal space, using the same transformed rows as the Schur solve.
        Vec point,mult;
        auto identify = [&](int passes) {
            if (point.empty()) {
                point = base;
                mult.assign(m,0.);
                if (reuse) {
                    mult=last_y;
                    for (int i=0; i<m; ++i) if (mult[i]) {
                        const double* row=materialize(i);
                        for (int j=0; j<n; ++j) point[j]-=row[j]*mult[i];
                    }
                }
            }
            for (int pass=0; pass<passes; ++pass) {
                ++s.sweeps;
                for (int i=0; i<m; ++i) {
                    const double* v = materialize(i);
                    double d = dense.gram[i*m+i];
                    if (!(d>0.) || !std::isfinite(d)) return false;
                    double z = Dense::inner(point.data(),v,n)+d*mult[i];
                    double next = (z-std::clamp(z,l[i],u[i]))/d;
                    double delta = mult[i]-next;
                    if (delta)
                        for (int j=0; j<n; ++j) point[j] += delta*v[j];
                    mult[i] = next;
                }
            }
            for (int i=0; i<m; ++i)
                active[i] = l[i]==u[i] ? 2 : mult[i]>0 ? 1 : mult[i]<0 ? -1 : 0;
            return true;
        };
        int batches = 0;
        Ids current;
        for (int step = 1; step <= opt.max_newton; ++step) {
            s.newton = step;
            current.clear();
            rhs.clear();
            int count = int(std::count_if(active.begin(),active.end(),[](int z){return z!=0;}));
            if ((batches==0 && count>3*n/4 && step>1) ||
                (batches>0 && (step%3==1 || count>n))) {
                if (batches==5 || !identify((reuse ? 2 : 8)<<(2*batches))) return false;
                ++batches;
                if (std::count_if(active.begin(),active.end(),[](int z){return z!=0;})>n)
                    continue;
            }
            for (int i = 0; i < m; ++i) if (active[i]) {
                if (int(current.size()) == n) return false;
                current.push_back(i);
                double* v = materialize(i);
                double b = active[i] == 1 ? u[i] : l[i];
                rhs.push_back(Dense::inner(base.data(),v,n)-b);
            }
            int r = int(current.size());
            if (dense.previous != current) {
                dense.previous.clear();
                dense.small.resize(r*r);
                for (int i = 0; i < r; ++i)
                    for (int j = i; j < r; ++j)
                        dense.small[i*r+j] = dense.gram[current[i]*m+current[j]];
                ++s.factorizations;
                if (!Dense::factor(dense.small,r)) {
                    if (batches && batches<5) {
                        if (!identify((reuse ? 2 : 8)<<(2*batches))) return false;
                        ++batches;
                        continue;
                    }
                    return false;
                }
                dense.previous = current;
            }
            Dense::forward(dense.small,rhs.data(),r);
            Dense::backward(dense.small,rhs,r);
            s.x = base;
            std::fill(s.y.begin(),s.y.end(),0.);
            for (int i = 0; i < r; ++i) {
                int j = current[i];
                s.y[j] = rhs[i];
                const double* v = dense.rows.data()+j*n;
                for (int k = 0; k < n; ++k) s.x[k] -= v[k]*rhs[i];
            }
            if (diagonal) project(s.x.data());
            else Dense::backward(dense.r,s.x,n);
            bool changed = false;
            for (int i = 0; i < m; ++i) if (active[i] != 2) {
                int t = active[i];
                if (t) {
                    // Release wrong-sign multipliers before testing the
                    // opposite face; an unconditional Schur diagonal can
                    // severely overestimate the conditional displacement.
                    if (t*s.y[i] < -opt.abs_tol/4) t = 0;
                } else {
                    double z = a.dot(i,s.x);
                    t = z > u[i]+opt.abs_tol/4 ? 1 : z < l[i]-opt.abs_tol/4 ? -1 : 0;
                }
                changed |= t != active[i];
                active[i] = t;
            }
            if (!changed) {
                if (!optimal(q,l,u,s)) return false;
                s.status = Status::solved;
                return true;
            }
        }
        return false;
    }

    // Sparse Hessian with long-range constraints. Reuse one factor of P
    // across changing active sets; PCG sees only products A_W P^-1 A_W^T.
    // Strict diagonal dominance is sufficient for SPD, not necessary.
    bool iterative = false, h_ready = false;
    Vec weights;
    void select_iterative() {
        if (n < 96 || m < 8 || m > 4LL*n || p.val.size() > size_t(n)*8 ||
            a.val.size() > size_t(n)*16) return;
        size_t span = 0;
        for (int i = 0; i < m; ++i)
            if (a.ptr[i+1] > a.ptr[i]) span += a.col[a.ptr[i+1]-1]-a.col[a.ptr[i]];
        if (span < size_t(n)*16) return;
        Vec radius(n);
        for (int i = 0; i < n; ++i)
            for (int k = p.ptr[i]; k < p.ptr[i+1]; ++k) if (p.col[k] != i) {
                radius[i] += std::abs(p.val[k]);
                radius[p.col[k]] += std::abs(p.val[k]);
            }
        for (int i = 0; i < n; ++i) if (!(radius[i] < .9*diag[i])) return;
        weights.assign(m,0.);
        for (int i = 0; i < m; ++i) {
            double d = 0;
            for (int k = a.ptr[i]; k < a.ptr[i+1]; ++k)
                d += a.val[k]*a.val[k]/diag[a.col[k]];
            if (!(d > 0) || !std::isfinite(d) || !std::isfinite(1./d)) return;
            weights[i] = 1./d;
        }
        iterative = true;
    }
    bool schur(const Vec& q,const Vec& l,const Vec& u,Result& s) {
        Vec base(n), tmp(n), empty, residual(m), dir(m), product(m);
        if (!diagonal && !h_ready) {
            ++s.factorizations;
            ready = direct_ready = false;
            if (!factor.build(p,a,Ids(m,0),0.,{},opt.max_profile)) return false;
            h_ready = true;
        }
        auto inverse = [&](Vec& v) {
            if (diagonal) {
                for (int i = 0; i < n; ++i) v[i] /= diag[i];
            } else factor.solve(v,empty);
        };
        for (int j = 0; j < n; ++j) base[j] = -q[j];
        inverse(base);
        Ids work;
        work.reserve(m);
        for (int step = 1; step <= std::min(8,opt.max_newton); ++step) {
            s.newton = step;
            work.clear();
            double rz = 0, err = 0;
            std::fill(s.y.begin(),s.y.end(),0.);
            for (int i = 0; i < m; ++i) if (active[i]) {
                work.push_back(i);
                residual[i] = a.dot(i,base) - (active[i] == 1 ? u[i] : l[i]);
                dir[i] = weights[i]*residual[i];
                rz += residual[i]*dir[i];
                err = std::max(err,std::abs(residual[i]));
            }
            if (work.size() > size_t(n)) return false;
            for (int it = 0; err > .25*opt.abs_tol; ++it) {
                if (it >= 64 || !(rz > 0) || !std::isfinite(rz)) return false;
                ++s.krylov;
                std::fill(tmp.begin(),tmp.end(),0.);
                for (int i : work) a.add(i,dir[i],tmp);
                inverse(tmp);
                double den = 0.;
                for (int i : work) {
                    product[i] = a.dot(i,tmp);
                    den += dir[i]*product[i];
                }
                if (!(den > 0) || !std::isfinite(den)) return false;
                double alpha = rz/den, next = 0.;
                err = 0;
                for (int i : work) {
                    s.y[i] += alpha*dir[i];
                    residual[i] -= alpha*product[i];
                    err = std::max(err,std::abs(residual[i]));
                    next += weights[i]*residual[i]*residual[i];
                }
                double beta = next/rz;
                for (int i : work) dir[i] = weights[i]*residual[i]+beta*dir[i];
                rz = next;
            }
            for (int j = 0; j < n; ++j) s.x[j] = -q[j];
            for (int i : work) a.add(i,-s.y[i],s.x);
            inverse(s.x);
            if (optimal(q,l,u,s)) { s.status = Status::solved; return true; }
            bool changed = false;
            for (int i = 0; i < m; ++i) if (active[i] != 2) {
                double w = ax[i]+s.y[i]/weights[i];
                int v = w > u[i] ? 1 : w < l[i] ? -1 : 0;
                changed |= active[i] != v;
                active[i] = v;
            }
            if (!changed) return false;
        }
        return false;
    }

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
            if (row_scale[i] < 1.) {
                double roundoff = 4*std::numeric_limits<double>::epsilon()*std::abs(z);
                if (std::abs(z-std::clamp(z,l[i],u[i])) > tol*row_scale[i]+roundoff) ok = false;
            }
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
        for (int j = 0; j < n; ++j) {
            // With positive diagonal curvature, a very large x and its
            // balancing multiplier may not admit an absolutely exact
            // binary64 representation. Account for rounding in Pjj*xj,
            // not the magnitude of cancelling terms inside A or P.
            double rounding = diagonal && diag[j] > 0
                            ? 4*std::numeric_limits<double>::epsilon()*std::abs(grad[j]) : 0.;
            if (!stationarity[j].near_zero(tol+rounding)) return false;
        }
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
    bool primal_witness(const Vec& v, const Vec& l, const Vec& u) const {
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
    }
    bool primal_ray(Vec& v, const Vec& l, const Vec& u) {
        return ray(v,[&] { return primal_witness(v,l,u); });
    }
    // A signed cycle in a graph of differences is a sparse Farkas candidate.
    // Inspect a bounded number of fundamental paths, not all simple cycles.
    // Graph arithmetic proposes a vector; only expansion arithmetic accepts it.
    bool circuit(const Vec& l,const Vec& u,Result& s) const {
        if (m < 2 || m > 16000000 || n > 16000000 || a.val.size() > 4*size_t(m)) return false;
        Ids head(n+1,-1), next(2*m);
        std::vector<Arc> graph(m);
        int count = 0;
        for (int t = 0; t < m; ++t) {
            int k = a.ptr[t], width = a.ptr[t+1]-k;
            if (width < 1 || width > 2 || !a.val[k] ||
                (width==2 && a.val[k]!=-a.val[k+1]) || (l[t]==-inf && u[t]==inf)) continue;
            int i = a.col[k], j = width==1 ? n : a.col[k+1];
            graph[t] = {i,j,a.val[k]};
            next[2*t] = head[i]; head[i] = 2*t;
            next[2*t+1] = head[j]; head[j] = 2*t+1;
            ++count;
        }
        if (count < 2) return false;
        Ids parent(n+1,-1), depth(n+1,-1), queue;
        queue.reserve(n+1);
        for (int root = n; root >= 0; --root) if (depth[root] < 0 && head[root] >= 0) {
            depth[root] = 0;
            queue.clear();
            queue.push_back(root);
            for (size_t k = 0; k < queue.size(); ++k) {
                int i = queue[k];
                for (int h = head[i]; h >= 0; h = next[h]) {
                    const auto& e = graph[h/2];
                    int j = h%2 ? e.i : e.j;
                    if (depth[j] >= 0) continue;
                    depth[j] = depth[i]+1;
                    parent[j] = h;
                    queue.push_back(j);
                }
            }
        }
        Ids cycle;
        Vec v(m);
        size_t remaining = 12*size_t(n+m);
        int attempts = 0;
        for (int t = 0; t < m; ++t) if (graph[t].c) {
            int left = graph[t].i, right = graph[t].j;
            if ((parent[left]>=0 && parent[left]/2==t) ||
                (parent[right]>=0 && parent[right]/2==t)) continue;
            cycle.clear();
            cycle.push_back(2*t); // even encodes +1, odd encodes -1
            while (left != right) {
                if (!remaining--) return false;
                bool up = depth[right] >= depth[left];
                int& a0 = up ? right : left;
                int h = parent[a0];
                if (h < 0) return false;
                cycle.push_back(h^int(up));
                a0 = h%2 ? graph[h/2].j : graph[h/2].i;
            }
            // At most two distinct significands permit cross multiplication
            // with no division. Otherwise try an exactly representable LCM
            // of their odd parts. Neither route rounds ratios such as 1/3.
            auto odd = [](double mantissa,int& exponent) {
                auto v = std::uint64_t(std::scalbn(mantissa,53));
                int shift = std::countr_zero(v);
                exponent += shift-53;
                return v>>shift;
            };
            constexpr std::uint64_t cap = (std::uint64_t(1)<<53)-1;
            double first = 0., second = 0.;
            std::uint64_t lcm = 1;
            int low = 2000, high = -2000;
            bool many = false;
            for (int h : cycle) {
                int e;
                double b = std::frexp(std::abs(graph[h/2].c),&e);
                low = std::min(low,e); high = std::max(high,e);
                if (!first) first = b;
                else if (b!=first && !second) second = b;
                else if (b!=first && b!=second) many = true;
                if (lcm) {
                    auto part = odd(b,e);
                    auto factor = part/std::gcd(lcm,part);
                    lcm = lcm <= cap/factor ? lcm*factor : 0;
                }
            }
            if ((many && !lcm) || high-low>1750) continue;
            int scale = std::clamp((low+high)/2,-800,800);
            for (double sign : {1.,-1.}) {
                Sum support;
                for (int h : cycle) {
                    int e, k = h/2;
                    double c = graph[k].c;
                    double b = std::frexp(std::abs(c),&e);
                    double other = second ? (b==first ? second : first) : 1.;
                    if (many) other = double(lcm/odd(b,e));
                    double d = std::copysign(std::scalbn(other,scale-e),c);
                    v[k] = (h%2 ? -sign : sign)*d;
                    support.add(v[k],v[k]>0 ? u[k] : l[k]);
                }
                if (!support.negative()) continue;
                if (++attempts > 8) return false;
                if (primal_witness(v,l,u)) {
                    s.certificate = std::move(v);
                    s.status = Status::primal_infeasible;
                    return true;
                }
            }
            for (int h : cycle) v[h/2] = 0.;
        }
        return false;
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

    // For tight interval systems with local rows, eliminate slack pairs
    // together. The resulting normal matrix is pentadiagonal except for
    // one permitted border (variable zero), eliminated last.
    bool band(const Vec& q,const Vec& l,const Vec& u,Result& s) {
        if (n<48 || n>65536 || m<2*n || m>4*n ||
            p.val.size()>4*size_t(n) || a.val.size()>3*size_t(m) ||
            opt.max_profile<4*size_t(n+2)) return false;
        for (int i=0; i<n; ++i)
            for (int k=p.ptr[i]; k<p.ptr[i+1]; ++k)
                if (p.col[k] && i-p.col[k]>2) return false;
        for (int i=0; i<m; ++i) {
            if (!std::isfinite(l[i]) || !std::isfinite(u[i]) || l[i]==u[i]) return false;
            int r=a.ptr[i], end=a.ptr[i+1];
            if (r==end || end-r>3) return false;
            if (!a.col[r]) ++r;
            if (r<end && a.col[end-1]-a.col[r]>2) return false;
        }
        struct Node { double d=0., one=0., two=0., border=0.; };
        struct Side { double h=1., z=1., distance, dz, dh, weight, cross; };
        std::vector<Node> base(n+2),factor_band;
        std::vector<Side> upper(m),lower(m);
        auto entry = [](auto& mat,int i,int j) -> double& {
            if (i==j) return mat[i].d;
            if (!j) return mat[i].border;
            return i==j+1 ? mat[j].one : mat[j].two;
        };
        constexpr double reg=1e-9;
        Vec dx(n+2);
        for (int i=0; i<n; ++i) {
            base[i].d=reg;
            for (int k=p.ptr[i]; k<p.ptr[i+1]; ++k)
                entry(base,i,p.col[k])+=p.val[k];
        }
        auto factorize = [&] {
            ++s.factorizations;
            factor_band=base;
            for (int t=0; t<m; ++t) {
                double w=upper[t].weight+lower[t].weight;
                for (int k=a.ptr[t]; k<a.ptr[t+1]; ++k)
                    for (int j=a.ptr[t]; j<=k; ++j)
                        entry(factor_band,a.col[k],a.col[j])+=w*a.val[k]*a.val[j];
            }
            for (int i=1; i<n; ++i) {
                auto& v=factor_band[i];
                auto& b=factor_band[i+1];
                auto& c=factor_band[i+2];
                if (!(v.d>0.) || !std::isfinite(v.d)) return false;
                v.d=1./v.d;
                double t1=v.one, t2=v.two, t0=v.border;
                v.one*=v.d; v.two*=v.d; v.border*=v.d;
                b.d-=t1*v.one; b.one-=t1*v.two; b.border-=t1*v.border;
                c.d-=t2*v.two; c.border-=t2*v.border;
                factor_band[0].d-=t0*v.border;
            }
            return factor_band[0].d>0. && std::isfinite(factor_band[0].d);
        };
        auto direction = [&](double center,double& ap,double& ad) {
            auto dual = [&](Side& b) {
                b.dz=(b.z*b.distance-b.cross+center)/(b.h+reg*b.z);
                return b.dz;
            };
            for (int j=0; j<n; ++j) dx[j]=-grad[j];
            dx[n]=dx[n+1]=0.;
            for (int t=0; t<m; ++t) a.add(t,dual(lower[t])-dual(upper[t]),dx);
            for (int i=1; i<n; ++i) {
                const auto& v=factor_band[i];
                dx[i+1]-=v.one*dx[i];
                dx[i+2]-=v.two*dx[i];
                dx[0]-=v.border*dx[i];
                dx[i]*=v.d;
            }
            dx[0]/=factor_band[0].d;
            for (int i=n-1; i>0; --i) {
                const auto& v=factor_band[i];
                dx[i]-=v.one*dx[i+1]+v.two*dx[i+2]+v.border*dx[0];
            }
            ap=ad=1.;
            auto step = [&](Side& b,double v) {
                b.dz+=b.weight*v;
                b.dh=-(b.distance+b.h+v)+reg*b.dz;
                if (b.dz<0) ad=std::min(ad,-b.z/b.dz);
                if (b.dh<0) ap=std::min(ap,-b.h/b.dh);
                b.cross=b.dh*b.dz;
            };
            for (int t=0; t<m; ++t) {
                double v=a.dot(t,dx);
                step(upper[t],v);
                step(lower[t],-v);
            }
        };
        for (int it=0; it<40; ++it) {
            ++s.interior; ++s.band_iterations;
            p.symmetric_product(s.x,grad);
            for (int j=0; j<n; ++j) grad[j]+=q[j];
            double mu=0.;
            auto init = [&](Side& b,double v) {
                b.distance=v; b.cross=0.;
                b.weight=b.z/(b.h+reg*b.z);
                mu+=b.z*b.h;
            };
            for (int t=0; t<m; ++t) {
                double v=a.dot(t,s.x);
                init(upper[t],v-u[t]); init(lower[t],l[t]-v);
                s.y[t]=upper[t].z-lower[t].z;
                a.add(t,s.y[t],grad);
            }
            mu/=2*m;
            if (!(mu>0.) || !std::isfinite(mu)) return false;
            if (mu<.1*opt.abs_tol) {
                // optimal() overwrites grad, so restore it on a miss.
                if (optimal(q,l,u,s)) { s.status=Status::solved; return true; }
                for (int j=0; j<n; ++j) grad[j]+=q[j]+aty[j];
            }
            if (!factorize()) return false;
            double ap,ad,affine=0.;
            direction(0.,ap,ad);
            for (const auto* side : {&upper,&lower})
                for (auto& b : *side) affine+=(b.z+ad*b.dz)*(b.h+ap*b.dh);
            double ratio=std::clamp(affine/(2*m*mu),0.,1.);
            direction(mu*ratio*ratio*ratio,ap,ad);
            ap*=.9995; ad*=.9995;
            for (int j=0; j<n; ++j) s.x[j]+=ap*dx[j];
            for (auto* side : {&upper,&lower})
                for (auto& b : *side) {
                    b.z+=ad*b.dz;
                    b.h+=ap*b.dh;
                    if (!(b.z>0) || !(b.h>0)) return false;
                }
        }
        return false;
    }

    // Infeasible-start predictor/corrector for difficult small QPs. Reduce
    // inequality slacks before factorization, instead of materializing a
    // saddle system with one LDL row per bound. Factor once per pair of
    // affine/centering solves. Everything below uses local scaled copies.
    bool reduced(const Vec& q, const Vec& l, const Vec& u, Result& s, double reg) {
        if (n > 131072) return false;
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
        Ids eq, row;
        Vec sign, bound, b;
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
        // Precompute a scatter index for each lower-triangle outer-product
        // term. This bounds setup by actual row support rather than by span.
        size_t terms = 0;
        for (int i : row) {
            size_t width = g.ptr[i+1]-g.ptr[i];
            terms += width*(width+1)/2;
            if (terms > 4000000) return false;
        }
        Ids scatter;
        scatter.reserve(terms);
        size_t triangle = size_t(n)*(n+1)/2;
        if (terms > 4*triangle && triangle <= std::min<size_t>(opt.max_profile,800000)) {
            // Tall, dense constraints touch the same small matrix repeatedly.
            for (int i = 0; i < n; ++i) {
                for (int j = 0; j <= i; ++j) base.col.push_back(j);
                base.ptr.push_back(static_cast<int>(base.col.size()));
            }
            base.val.resize(triangle,0.);
            for (int i = 0; i < n; ++i)
                for (int k = h.ptr[i]; k < h.ptr[i+1]; ++k)
                    base.val[base.ptr[i]+h.col[k]] = h.val[k];
            for (int i : row)
                for (int k = g.ptr[i]; k < g.ptr[i+1]; ++k)
                    for (int v = g.ptr[i]; v <= k; ++v)
                        scatter.push_back(base.ptr[g.col[k]]+g.col[v]);
        } else {
            std::vector<Ids> structure(n);
            for (int i = 0; i < n; ++i)
                structure[i].assign(h.col.begin()+h.ptr[i],h.col.begin()+h.ptr[i+1]);
            for (int i : row)
                for (int k = g.ptr[i]; k < g.ptr[i+1]; ++k)
                    structure[g.col[k]].insert(structure[g.col[k]].end(),
                                               g.col.begin()+g.ptr[i],g.col.begin()+k+1);
            auto index = [&](int i, int j) {
                const auto& cols = structure[i];
                return base.ptr[i]+int(std::lower_bound(cols.begin(),cols.end(),j)-cols.begin());
            };
            for (int i = 0; i < n; ++i) {
                auto& cols = structure[i];
                std::sort(cols.begin(),cols.end());
                cols.erase(std::unique(cols.begin(),cols.end()),cols.end());
                if (cols.size()+base.val.size() > std::min<size_t>(opt.max_profile,800000)) return false;
                base.col.insert(base.col.end(),cols.begin(),cols.end());
                base.val.resize(base.col.size(),0.);
                base.ptr.push_back(static_cast<int>(base.val.size()));
                for (int k = h.ptr[i]; k < h.ptr[i+1]; ++k)
                    base.val[index(i,h.col[k])] = h.val[k];
            }
            for (int i : row)
                for (int k = g.ptr[i]; k < g.ptr[i+1]; ++k)
                    for (int v = g.ptr[i]; v <= k; ++v)
                        scatter.push_back(index(g.col[k],g.col[v]));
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
            size_t pos = 0;
            for (int r = 0; r < ni; ++r) {
                int i = row[r];
                for (int k = g.ptr[i]; k < g.ptr[i+1]; ++k) {
                    double f = d[r]*g.val[k];
                    for (int v = g.ptr[i]; v <= k; ++v)
                        system.val[scatter[pos++]] += f*g.val[v];
                }
            }
            ++s.factorizations;
            if (!factor.build(system,e,all,reg,neg,opt.max_profile,it > 0)) return false;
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
    Solver(Csr P, Csr A, Options o = {}) : p(std::move(P)), a(std::move(A)), opt(o) {
        if (p.ptr.size() < 2 || a.ptr.empty() ||
            p.ptr.size()+a.ptr.size() >= static_cast<size_t>(std::numeric_limits<int>::max()) ||
            !std::isfinite(o.abs_tol) || !std::isfinite(o.rel_tol) ||
            o.abs_tol <= 0 || o.rel_tol < 0 || o.max_admm < 1 || o.max_newton < 0)
            throw std::invalid_argument("invalid dimensions or settings");
        n = p.rows(); m = a.rows();
        p.validate(n,true); a.validate(n,false);
        bool graph = false, multiface = false;
        if (!matching() && !select_sweep()) {
            graph = forest_candidate();
            if (!graph) multiface = general_candidate();
            if (!graph && !multiface) order();
        }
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
            if (p.col[k] != j) diagonal = separable = false;
            else diag[j] = p.val[k];
        }
        row_scale.resize(m);
        for (int i = 0; i < m; ++i) {
            if (a.ptr[i+1]-a.ptr[i] > 1) separable = false;
            for (int k = a.ptr[i]; k < a.ptr[i+1]; ++k)
                row_scale[i] = std::max(row_scale[i],std::abs(a.val[k]));
            if (!row_scale[i]) zero_rows.push_back(i);
        }
        if (blocks.empty() && box_row.empty()) {
            dense.select(n,m,p,a,opt.max_profile,diagonal);
            if (graph) prepare_forest();
            if (multiface) prepare_general();
            if (!dense.eligible && arcs.empty()) select_iterative();
        }
        grad.resize(n); aty.resize(n); ax.resize(m);
        active.assign(m,0);
    }

    // Warm starts reuse a working set and its factor while q or bounds change.
    Result solve(const Vec& q, const Vec& l, const Vec& u) {
        if (perm.empty()) return solve_impl(q,l,u);
        if (q.size() != size_t(n)) throw std::invalid_argument("bad q");
        Vec tmp(n);
        for (int i = 0; i < n; ++i) tmp[perm[i]] = q[i];
        Result s = solve_impl(tmp,l,u);
        auto undo = [&](Vec& v) {
            for (int i = 0; i < n; ++i) tmp[i] = v[perm[i]];
            v.swap(tmp);
        };
        undo(s.x);
        if (s.status == Status::dual_infeasible) undo(s.certificate);
        return s;
    }

private:
    Result solve_impl(const Vec& q, const Vec& l, const Vec& u) {
        double qnorm = detail::norm(q);
        if (q.size() != size_t(n) || l.size() != size_t(m) || u.size() != size_t(m) ||
            !std::isfinite(qnorm)) throw std::invalid_argument("bad vectors");
        for (int i = 0; i < m; ++i)
            if (!(l[i] <= u[i]) || l[i] == inf || u[i] == -inf)
                throw std::invalid_argument("invalid bounds");
        Result s;
        s.x.resize(n); s.y.resize(m);
        reuse=history && nearby(q,l,u);
        const bool cold=first_call; first_call=false;
        const bool continue_local=local_history && reuse;
        history=local_history=false;
        for (int i : zero_rows) if (l[i] > 0 || u[i] < 0) {
            s.certificate.assign(m,0.);
            s.certificate[i] = l[i] > 0 ? -1 : 1;
            s.status = Status::primal_infeasible;
            return s;
        }
        if (separable) { boxes(q,l,u,s); return s; }
        if (!blocks.empty() && opt.max_newton) {
            if (strips(q,l,u,s)) return s;
            s.x.assign(n,0.); s.y.assign(m,0.);
        }
        if (!box_row.empty() && opt.max_newton) {
            if (sweep(q,l,u,s)) return s;
            s.x.assign(n,0.); s.y.assign(m,0.);
        }
        // A residual tolerance must not mask contradictory copies of the
        // same equality. Compare sorted row content, never just a hash.
        int eqcount = 0;
        for (int i = 0; i < m; ++i) eqcount += l[i] == u[i];
        if (eqcount > 1 && !indexed) {
            Ids head(m,-1), next(m);
            for (int i = 0; i < m; ++i) if (row_scale[i]) {
                size_t hash = 0;
                for (int k = a.ptr[i]; k < a.ptr[i+1]; ++k)
                    hash = hash*131 + std::hash<double>{}(a.val[k]) + a.col[k];
                size_t key = hash % size_t(m);
                int j = head[key];
                for (; j >= 0; j = next[j]) {
                    if (a.ptr[i+1]-a.ptr[i] != a.ptr[j+1]-a.ptr[j]) continue;
                    if (std::equal(a.col.begin()+a.ptr[i],a.col.begin()+a.ptr[i+1],a.col.begin()+a.ptr[j]) &&
                        std::equal(a.val.begin()+a.ptr[i],a.val.begin()+a.ptr[i+1],a.val.begin()+a.ptr[j])) break;
                }
                if (j >= 0) copies.emplace_back(i,j);
                else { next[i] = head[key]; head[key] = i; }
            }
            indexed = true;
        }
        if (!copies.empty()) {
            Ids lower(m), upper(m);
            std::iota(lower.begin(),lower.end(),0);
            upper = lower;
            for (auto [i,j] : copies) {
                if (l[i] > l[lower[j]]) lower[j] = i;
                if (u[i] < u[upper[j]]) upper[j] = i;
                if (l[lower[j]] > u[upper[j]]) {
                    s.certificate.assign(m,0.);
                    s.certificate[upper[j]] = 1.;
                    s.certificate[lower[j]] = -1.;
                    s.status = Status::primal_infeasible;
                    return s;
                }
            }
        }
        for (int i = 0; i < m; ++i) {
            if (l[i] == u[i]) active[i] = 2;
            else if (!ready || active[i] == 2 || (active[i] == 1 && u[i] == inf) ||
                     (active[i] == -1 && l[i] == -inf)) active[i] = 0;
        }
        if (eqcount == m && m >= 2 && a.val.size() <= 2*size_t(m) &&
            circuit(l,u,s)) return s;
        if (diagonal && opt.max_newton &&
            qnorm*std::numeric_limits<double>::epsilon() > opt.abs_tol/16 &&
            std::all_of(diag.begin(),diag.end(),[](double v){return v>0.;})) {
            // Avoid loss of a large exact unconstrained minimizer to a
            // proximal shift. Its feasibility is still checked in full.
            for (int i = 0; i < n; ++i) s.x[i] = -q[i]/diag[i];
            if (optimal(q,l,u,s)) { s.status = Status::solved; return s; }
            std::fill(s.x.begin(),s.x.end(),0.);
        }
        if (cold && opt.accelerate_cold && opt.max_newton) {
            if (splitting(q,l,u,s)) return s;
            s.x.assign(n,0.); s.y.assign(m,0.);
        }
        if (!tau.empty() && opt.max_newton) {
            if (general(q,l,u,s)) { remember(q,l,u,s); return s; }
            s.x.assign(n,0.);
            s.y.assign(m,0.);
            for (int i = 0; i < m; ++i) active[i] = l[i] == u[i] ? 2 : 0;
        }
        if (!arcs.empty() && opt.max_newton) {
            if (forest(q,l,u,s)) {
                if (!diagonal) remember(q,l,u,s);
                return s;
            }
            if (eqcount != m && circuit(l,u,s)) return s;
            s.x.assign(n,0.);
            s.y.assign(m,0.);
            for (int i = 0; i < m; ++i) active[i] = l[i] == u[i] ? 2 : 0;
        }
        if (dense.eligible && opt.max_newton) {
            if (pinned(q,l,u,s)) return s;
            s.x.assign(n,0.);
            s.y.assign(m,0.);
            if (reuse) {
                s.predicted=true;
                for (int i=0; i<m; ++i)
                    active[i]=l[i]==u[i] ? 2 : last_y[i]>0 ? 1 : last_y[i]<0 ? -1 : 0;
            }
            if (condensed(q,l,u,s)) { remember(q,l,u,s); return s; }
            s.x.assign(n,0.);
            s.y.assign(m,0.);
            for (int i = 0; i < m; ++i) active[i] = l[i] == u[i] ? 2 : 0;
        }
        if (iterative && opt.max_newton && eqcount < m) {
            if (schur(q,l,u,s)) return s;
            s.x.assign(n,0.);
            s.y.assign(m,0.);
            for (int i = 0; i < m; ++i) active[i] = l[i] == u[i] ? 2 : 0;
        }
        if (opt.max_newton && !eqcount && m>=2LL*n) {
            if (band(q,l,u,s)) return s;
            s.x.assign(n,0.);
            s.y.assign(m,0.);
        }
        h_ready = false;
        // Start equality-only solves without a proximal shift. Otherwise a
        // perfectly feasible but nearly dependent row can be underweighted.
        if (opt.max_newton && eqcount == m && !ready) {
            if (!direct_ready) {
                ++s.factorizations;
                direct_ready = factor.build(p,a,active,0.,Vec(m,0.),opt.max_profile);
            }
            if (direct_ready) {
                for (int i = 0; i < n; ++i) s.x[i] = -q[i];
                s.y = l;
                factor.solve(s.x,s.y);
                if (optimal(q,l,u,s)) { s.status = Status::solved; return s; }
                std::fill(s.x.begin(),s.x.end(),0.);
                std::fill(s.y.begin(),s.y.end(),0.);
            }
        }
        direct_ready = false;
        constexpr double delta = 1e-7;
        if (opt.max_newton && m > 4LL*n && interior(q,l,u,s)) return s;
        if (continue_local && !ready && !direct_ready) {
            if (project(q,l,u,s)) {
                retain_local(q,l,u,s);
                return s;
            }
            s.x.assign(n,0.);
            s.y.assign(m,0.);
        }
        int unchanged = 0;
        bool warm = ready;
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
                if (diagonal && n >= 128 && eqcount >= n/8) {
                    if (active[i]) {
                        if (active[i]*s.y[i] < -.1*opt.abs_tol) active[i] = 0;
                    } else {
                        active[i] = ax[i]>u[i] ? 1 : ax[i]<l[i] ? -1 : 0;
                    }
                } else {
                    double z = ax[i] + s.y[i];
                    active[i] = z > u[i] ? 1 : z < l[i] ? -1 : 0;
                }
            }
            if (warm && step == 1 && eqcount > n/4 && active != cached) {
                int changed = 0;
                for (int i = 0; i < m; ++i) changed += active[i] != cached[i];
                if (changed > n/16)
                    for (int i = 0; i < m; ++i) if (active[i] != 2) active[i] = 0;
            }
            unchanged = active == cached ? unchanged+1 : 0;
            if (unchanged >= 3) break;
            // A large number of simultaneous entrants on a general sparse
            // QP makes repeated active-set refactorizations expensive.
            if (n >= 48 && n <= 1024 && step >= 3 && m > n && eqcount < m &&
                std::count_if(active.begin(),active.end(),[](int v){return v!=0;}) > n)
                break;
        }
        if (opt.max_newton && m <= 4LL*n && interior(q,l,u,s)) {
            retain_local(q,l,u,s);
            return s;
        }
        if (eqcount != m && arcs.empty() && circuit(l,u,s)) return s;
        fallback(q,l,u,s);
        return s;
    }
};
} // namespace xqp
