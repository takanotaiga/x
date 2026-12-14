#pragma once
// Experimental small dense SPD path: I plus first differences D (D[0]=e0).
// P is full symmetric column-major; operands are disjoint and finite.
// The caller supplies P >= I/4 and l < [I;D] c < u for the center below.
// check() is a floating-point guard, not a proof of those assumptions.
#include <algorithm>
#include <cmath>

namespace reverse_path {

template<int N>
inline double row(const double* x, int i) {
    return i < N ? x[i] : i == N ? x[0] : x[i-N] - x[i-N-1];
}

// Same five original-unit tests as lateral_audit.py, but in double.
// Return false on any guard failure, including overflow.
template<int N>
bool check(const double* p, const double* q, const double* l, const double* u,
           const double* x, const double* y) {
    constexpr double tol = 1e-6;
    double c = .5*(u[N]+l[N]);
    double comp = 0., alpha = 0.;
    for (int i=0; i<2*N; ++i) {
        double z = row<N>(x,i), a = i <= N ? c : 0.;
        if (!(l[i]<a && a<u[i]) || !std::isfinite(y[i])) return false;
        if (!(std::abs(z-std::clamp(z+y[i],l[i],u[i])) <= tol)) return false;
        double v = std::max(z-u[i],l[i]-z);
        if (!(v <= tol)) return false;
        if (v > 0) alpha = std::max(alpha,v/std::abs(z-a));
        double h = y[i]*(z-(y[i] >= 0 ? u[i] : l[i]));
        if (!(std::abs(h) <= tol*(1.+std::abs(y[i])))) return false;
        comp += h;
    }
    double px[N]{}, f = 0., r2 = 0.;
    for (int j=0; j<N; ++j)
        for (int i=0; i<N; ++i) px[i] += p[j*N+i]*x[j];
    for (int i=0; i<N; ++i) {
        double at = y[i]+y[i+N]-(i+1<N ? y[i+N+1] : 0.);
        double r = px[i]+q[i]+at;
        double scale = 1.+std::max({std::abs(px[i]),std::abs(q[i]),std::abs(at)});
        if (!(std::abs(r) <= tol*scale)) return false;
        r2 += r*r;
        f += x[i]*(.5*px[i]+q[i]);
    }
    // Lower: evaluate Lagrangian at x, subtract ||gradient||^2/(2*mu).
    // Upper: retract toward c if any row violates a bound.
    double lower = f+comp-2*r2, upper = f;
    if (alpha > 0.) {
        double h[N], ph[N]{};
        for (int j=0; j<N; ++j) h[j] = x[j]+alpha*(c-x[j]);
        for (int j=0; j<N; ++j)
            for (int i=0; i<N; ++i) ph[i] += p[j*N+i]*h[j];
        upper = 0.;
        for (int j=0; j<N; ++j) upper += h[j]*(.5*ph[j]+q[j]);
    }
    return std::isfinite(lower) && std::isfinite(upper) &&
           std::abs(upper-lower) <= tol*(1.+std::max(std::abs(upper),std::abs(lower)));
}

template<int N>
class Workspace {
    static_assert(N>0 && N<=256);
    static constexpr int cap=12;
    struct Face { int row, sign; };
    Face set[cap];
    int used = 0;
    alignas(64) double b[N][N];  // P=B' B, lower triangular B with reciprocal diagonal

    static double dot(const double* a, const double* v, int end) {
        double s0=0., s1=0., s2=0., s3=0.;
        int j=0;
        for (; j+3<end; j+=4) {
            s0 += a[j]*v[j]; s1 += a[j+1]*v[j+1];
            s2 += a[j+2]*v[j+2]; s3 += a[j+3]*v[j+3];
        }
        double sum=(s0+s1)+(s2+s3);
        for (; j<end; ++j) sum += a[j]*v[j];
        return sum;
    }

    // Process the far end of the path first. B^{-T} preserves prefixes.
    bool factor(const double* p) {
        for (int i=0; i<N; ++i) std::copy_n(p+i*N,i+1,b[i]);
        for (int hi=N; hi>0; hi-=4) {
            int lo=std::max(0,hi-4);
            for (int i=hi-1; i>=lo; --i) {
                for (int t=hi-1; t>i; --t) {
                    double v=b[t][i];
                    for (int j=0; j<=i; ++j) b[i][j] -= v*b[t][j];
                }
                if (!(b[i][i]>0.) || !std::isfinite(b[i][i])) return false;
                double inv=b[i][i]=1./std::sqrt(b[i][i]);
                for (int j=0; j<i; ++j) b[i][j] *= inv;
            }
            for (int i=0; i<lo; ++i) {
                double a=b[lo][i], c=b[lo+1][i], d=b[lo+2][i], e=b[lo+3][i];
                for (int j=0; j<=i; ++j)
                    b[i][j] -= (a*b[lo][j]+c*b[lo+1][j])+(d*b[lo+2][j]+e*b[lo+3][j]);
            }
        }
        return true;
    }
    void transform(double* v, int end) const {
        for (int i=end-1; i>=0; --i) {
            double s=v[i]*=b[i][i];
            for (int j=0; j<i; ++j) v[j] -= s*b[i][j];
        }
    }

    // w=B x. Project the unconstrained target w0 onto the current
    // contact equalities: (R R') y=R w0-bound, R=A_set B^{-1}.
    bool project(const double* w0, const double* l, const double* u,
                 double* x, double* multipliers) const {
        double r[cap][N], gram[cap][cap];
        int end[cap];
        for (int i=0; i<used; ++i) {
            int k=set[i].row, j=k%N;
            end[i]=j+1;
            std::fill_n(r[i],j,0.);
            r[i][j]=1.;
            if (k>N) r[i][j-1]=-1.;
            transform(r[i],j+1);
            double rhs=dot(r[i],w0,j+1)-(set[i].sign>0 ? u[k] : l[k]);
            for (int t=0; t<=i; ++t) {
                double v=dot(r[i],r[t],std::min(end[i],end[t]));
                double pivot=v-dot(gram[i],gram[t],t);
                if (t==i) {
                    if (!(pivot>1.e-12*v) || !std::isfinite(pivot)) return false;
                    gram[i][i]=1./std::sqrt(pivot);
                    multipliers[i]=rhs*gram[i][i];
                } else {
                    gram[i][t]=pivot*gram[t][t];
                    rhs -= gram[i][t]*multipliers[t];
                }
            }
        }
        std::copy_n(w0,N,x);
        for (int i=used-1; i>=0; --i) {
            double s=multipliers[i]*=gram[i][i];
            if (!std::isfinite(s)) return false;
            for (int j=0; j<i; ++j) multipliers[j] -= s*gram[i][j];
            for (int j=0; j<end[i]; ++j) x[j] -= s*r[i][j];
        }
        for (int i=0; i<N; ++i) x[i]=(x[i]-dot(b[i],x,i))*b[i][i];
        return true;
    }

    bool propose(const double* q, const double* l, const double* u, double* x, double* y) {
        double w0[N], z[cap];
        for (int i=0; i<N; ++i) w0[i]=-q[i];
        transform(w0,N);
        bool active[2*N]{};
        for (int j=0; j<used; ++j) active[set[j].row]=true;
        for (int step=0; step<16; ++step) {
            if (!project(w0,l,u,x,z)) return false;
            int drop=-1;
            double worst=-1.e-9;
            for (int j=0; j<used; ++j) {
                double signed_y=set[j].sign*z[j];
                if (signed_y<worst) { worst=signed_y; drop=j; }
            }
            if (drop>=0) {
                active[set[drop].row]=false;
                set[drop]=set[--used];
                continue;
            }
            Face add{-1,0};
            double violation=1.e-9;
            for (int i=0; i<2*N; ++i) if (!active[i]) {
                double v=row<N>(x,i);
                if (v-u[i]>violation) { violation=v-u[i]; add={i,1}; }
                if (l[i]-v>violation) { violation=l[i]-v; add={i,-1}; }
            }
            if (add.row<0) {
                std::fill_n(y,2*N,0.);
                for (int i=0; i<used; ++i) y[set[i].row]=z[i];
                return true;
            }
            if (used==cap) return false;
            active[add.row]=true;
            set[used++]=add;
        }
        return false;
    }
public:
    // Rebuild the numerical factor every call. Only the signed set persists.
    // On false, disregard outputs; the benchmark calls stock from scratch.
    bool solve(const double* p, const double* q, const double* l, const double* u,
               double* x, double* y) {
        if (factor(p) && propose(q,l,u,x,y) && check<N>(p,q,l,u,x,y)) return true;
        used=0;
        return false;
    }
};

} // namespace reverse_path
