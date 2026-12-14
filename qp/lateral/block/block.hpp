#pragma once
// Opt-in follow-up to reverse.hpp, with exactly its input and guard contract.
// A = [I; D], D[0] = e_0, D[i] = e_i - e_{i-1}. No general A or equalities.
#include "../reverse/reverse.hpp"

namespace path_block {

struct Trace {
    int projections = 0;
    bool sparse_miss = false;
};

template<int N>
class Workspace {
    static_assert(2<=N && N<=256);
    reverse_path::Workspace<N> sparse;
    bool dense = false;
    int face[2*N];                         // -1 lower, 0 inactive, +1 upper

    // Solve a compact SPD problem. C stores the lower triangle (row major);
    // the elimination order and four-column update follow the Reverse kernel.
    static bool minimize(double c[][N], int n, double* z) {
        for (int hi=n; hi>0; hi-=4) {
            int lo=std::max(0,hi-4);
            for (int i=hi-1; i>=lo; --i) {
                for (int k=hi-1; k>i; --k) {
                    double v=c[k][i];
                    for (int j=0; j<=i; ++j) c[i][j] -= v*c[k][j];
                }
                if (!(c[i][i]>0.) || !std::isfinite(c[i][i])) return false;
                double v=c[i][i]=1./std::sqrt(c[i][i]);
                for (int j=0; j<i; ++j) c[i][j] *= v;
            }
            for (int i=0; i<lo; ++i) {
                double a=c[lo][i], b=c[lo+1][i], d=c[lo+2][i], e=c[lo+3][i];
                for (int j=0; j<=i; ++j)
                    c[i][j] -= (a*c[lo][j]+b*c[lo+1][j])+(d*c[lo+2][j]+e*c[lo+3][j]);
            }
        }
        for (int i=n-1; i>=0; --i) {
            double v=z[i]*=c[i][i];
            for (int j=0; j<i; ++j) z[j] -= v*c[i][j];
        }
        for (int i=0; i<n; ++i) {
            double v=z[i];
            for (int j=0; j<i; ++j) v -= c[i][j]*z[j];
            z[i]=v*c[i][i];
        }
        return true;
    }

    static void gradient(const double* p, const double* q, const double* x, double* g) {
        std::copy_n(q,N,g);
        for (int j=0; j<N; ++j) if (x[j]!=0.)
            for (int i=0; i<N; ++i) g[i] += p[j*N+i]*x[j];
    }

    struct Chain { int first, end, pin; };
    bool fit(const double* p, const double* q, const double* l, const double* u,
             double* x, double* y) {
        auto bound = [&](int i) { return face[i]>0 ? u[i] : l[i]; };
        // I[0] and D[0] coincide. Keep the tighter wall if both entered.
        if (face[0] && face[N]) {
            bool keep_first = face[0]*(bound(0)-bound(N))<=0.;
            face[keep_first ? N : 0]=0;
        }
        Chain chains[N], free[N];
        int count=0, n=0;
        for (int i=0; i<N;) {
            int start=i, pin=face[i] ? i : (i==0 && face[N] ? N : -1);
            bool conflict=false;
            x[i++]=0.;
            while (i<N && face[N+i]) {
                if (face[i]) { conflict |= pin>=0; pin=i; }
                x[i]=x[i-1]+bound(N+i);
                ++i;
            }
            // A linked path admits only one independent pin. Discard
            // competing guesses, solve for its free translation and let
            // the most violated wall anchor the next projection.
            if (conflict) {
                if (!start) face[N]=0;
                std::fill(face+start,face+i,0);
                pin=-1;
            }
            Chain group{start,i,pin};
            chains[count++]=group;
            if (pin<0) free[n++]=group;
            else {
                double shift=bound(pin)-x[pin%N];
                for (int k=start; k<i; ++k) x[k]+=shift;
            }
        }

        // x currently holds offsets o. Each free column of Z is the indicator
        // of one contiguous interval. Aggregate Z'PZ without materializing Z.
        double g[N];
        if (n) {
            double c[N][N], z[N], col[N];
            gradient(p,q,x,g);
            for (int i=0; i<n; ++i) {
                auto [a,b,unused]=free[i];
                double v=0.;
                for (int j=a; j<b; ++j) v-=g[j];
                z[i]=v;
                const double* values=p+a*N;
                if (b>a+1) {
                    std::copy_n(values,b,col);
                    for (int j=a+1; j<b; ++j)
                        for (int k=0; k<b; ++k) col[k]+=p[j*N+k];
                    values=col;
                }
                for (int j=0; j<=i; ++j) {
                    double s=values[free[j].first];
                    for (int k=free[j].first+1; k<free[j].end; ++k) s+=values[k];
                    c[i][j]=s;
                }
            }
            if (!minimize(c,n,z)) return false;
            for (int i=0; i<n; ++i)
                for (int k=free[i].first; k<free[i].end; ++k) x[k]+=z[i];
        }

        // Recover each pin by summing stationarity over its chain, then
        // recover edge forces by summing from the right endpoint.
        gradient(p,q,x,g);
        std::fill_n(y,2*N,0.);
        for (int i=0; i<count; ++i) {
            auto [a,b,pin]=chains[i];
            if (pin>=0) {
                double s=0.;
                for (int j=a; j<b; ++j) s-=g[j];
                y[pin]=s;
                g[pin%N]+=s;
            }
            double force=0.;
            for (int j=b-1; j>a; --j) y[N+j]=(force-=g[j]);
        }
        return true;
    }

public:
    // A refusal invalidates both output arrays. The benchmark then runs stock.
    bool solve(const double* p, const double* q, const double* l, const double* u,
               double* x, double* y, Trace& trace) {
        trace={};
        if (!dense) {
            if (sparse.solve(p,q,l,u,x,y)) return true;
            trace.sparse_miss=true;
            std::fill_n(face,2*N,0);
        }
        dense=false;
        for (int step=0; step<16; ++step) {
            ++trace.projections;
            if (!fit(p,q,l,u,x,y)) return false;
            int active=0;
            bool change=false;
            // A connected component has only one translation. For its box
            // bounds, add at most the worst violation per component.
            for (int i=0; i<N;) {
                int pin=-1, sign=0;
                double worst=1.e-9;
                do {
                    if (face[i]) {
                        if (face[i]*y[i]<-1.e-9) { face[i]=0; change=true; }
                        else ++active;
                    } else {
                        if (x[i]-u[i]>worst) { worst=x[i]-u[i]; pin=i; sign=1; }
                        if (l[i]-x[i]>worst) { worst=l[i]-x[i]; pin=i; sign=-1; }
                    }
                    ++i;
                } while (i<N && face[N+i]);
                if (pin>=0) { face[pin]=sign; change=true; }
            }
            double prev=0.;
            for (int i=0; i<N; ++i) {
                int k=N+i;
                // Clip only the activation guess, not the recovered primal.
                double a=std::min(u[i],std::max(l[i],x[i])), d=a-prev;
                prev=a;
                if (face[k]) {
                    if (face[k]*y[k]<-1.e-9) { face[k]=0; change=true; }
                    else ++active;
                } else if (d>u[k]+1.e-9 || d<l[k]-1.e-9) {
                    face[k]=d>u[k] ? 1 : -1;
                    change=true;
                }
            }
            if (!change) {
                if (!reverse_path::check<N>(p,q,l,u,x,y)) return false;
                dense=active>8;           // hysteresis below the sparse cap
                return true;
            }
        }
        return false;
    }
};

} // namespace path_block
