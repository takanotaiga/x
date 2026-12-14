#pragma once
#include "problem.hpp"

namespace network {

struct Trace { int proposals=0, eliminated=0, residual_rows=0; };

// Experimental small dense solver. Reuse only on unchanged dimensions
// and row ordering. The matrix coefficients themselves may change.
class Solver {
    using Matrix=double[max_n][max_n];
    Matrix c,r,gram;
    int face[max_m]{};
    struct Elimination {
        int row, count, var[max_n];
        double pivot, gain[max_n];
    } history[max_n];

    // B'B, lower triangular B with reciprocal diagonal. Eliminate a panel
    // of four pivots at once before updating the leading principal minor.
    static bool factor(Matrix& a, int n) {
        for (int hi=n; hi>0; hi-=4) {
            int lo=std::max(0,hi-4);
            for (int i=hi-1; i>=lo; --i) {
                for (int k=hi-1; k>i; --k) {
                    double v=a[k][i];
                    for (int j=0; j<=i; ++j) a[i][j]-=v*a[k][j];
                }
                if (!(a[i][i]>0.) || !std::isfinite(a[i][i])) return false;
                double inv=a[i][i]=1./std::sqrt(a[i][i]);
                for (int j=0; j<i; ++j) a[i][j]*=inv;
            }
            for (int i=0; i<lo; ++i) {
                double b=a[lo][i], d=a[lo+1][i], e=a[lo+2][i], f=a[lo+3][i];
                for (int j=0; j<=i; ++j)
                    a[i][j]-=(b*a[lo][j]+d*a[lo+1][j])+(e*a[lo+2][j]+f*a[lo+3][j]);
            }
        }
        return true;
    }
    static double dot(const double* a, const double* b, int n) {
        double s0=0.,s1=0.,s2=0.,s3=0.;
        int i=0;
        for (; i+3<n; i+=4) {
            s0+=a[i]*b[i]; s1+=a[i+1]*b[i+1];
            s2+=a[i+2]*b[i+2]; s3+=a[i+3]*b[i+3];
        }
        double v=(s0+s1)+(s2+s3);
        for (; i<n; ++i) v+=a[i]*b[i];
        return v;
    }
    static void inverse_transpose(const Matrix& a, int n, double* x) {
        for (int i=n-1; i>=0; --i) {
            double v=x[i]*=a[i][i];
            for (int j=0; j<i; ++j) x[j]-=v*a[i][j];
        }
    }
    static void inverse(const Matrix& a, int n, double* x) {
        for (int i=0; i<n; ++i) x[i]=(x[i]-dot(a[i],x,i))*a[i][i];
    }

    bool fit(const Problem& d, double* x, double* y, Trace& t) {
        // x[i] = offset[i] + gain[i] z[id[i]]. A fixed coordinate has
        // id=-1. Use x itself for the offsets while constructing the face.
        int id[max_n], residual[max_n], ne=0, nr=0;
        double gain[max_n];
        for (int j=0; j<d.n; ++j) { id[j]=j; gain[j]=1.; x[j]=0.; }
        auto bound=[&](int i) { return face[i]>0 ? d.u[i] : d.l[i]; };
        for (int i=0; i<d.m; ++i) if (face[i]) {
            if (ne+nr>=d.n) return false;
            const auto& a=d.rows[i];
            if (a.size>2) { residual[nr++]=i; continue; }
            double h=bound(i), b=0., e=0.;
            int j=-1,k=-1;
            for (int z=0; z<a.size; ++z) {
                int v=a.col[z];
                h-=a.val[z]*x[v];
                if (id[v]<0) continue;
                if (j<0 || id[v]==j) { j=id[v]; b+=a.val[z]*gain[v]; }
                else { k=id[v]; e=a.val[z]*gain[v]; }
            }
            if (std::abs(e)>std::abs(b)) { std::swap(e,b); std::swap(j,k); }
            if (j<0 || !(std::abs(b)>1.e-12) || !std::isfinite(b)) return false;
            auto& s=history[ne++];
            s.row=i; s.count=0; s.pivot=b;
            // Eliminate z[j] = h/b - (e/b) z[k]. Save its old Jacobian
            // column for reverse recovery of the signed contact force.
            for (int v=0; v<d.n; ++v) if (id[v]==j) {
                s.var[s.count]=v; s.gain[s.count++]=gain[v];
                x[v]+=gain[v]*(h/b);
                gain[v]*=-e/b;
                id[v]=k;
            }
        }
        int compact[max_n], n=0;
        for (int j=0; j<d.n; ++j) if (id[j]==j) compact[j]=n++;
        if (ne+n!=d.n || nr>n) return false;
        double w[max_n], g[max_n];
        if (!ne) {
            for (int i=0; i<n; ++i) {
                std::copy_n(d.p+i*n,i+1,c[i]);
                w[i]=-d.q[i];
            }
        } else {
            // Form Z'PZ and -Z'(P offset + q). Each row of Z has at
            // most one nonzero even on branched, weighted components.
            d.product(x,g);
            for (int j=0; j<n; ++j) { std::fill_n(c[j],n,0.); w[j]=0.; }
            for (int v=0; v<d.n; ++v) if (id[v]>=0) id[v]=compact[id[v]];
            for (int i=0; i<d.n; ++i) if (id[i]>=0) {
                w[id[i]]-=gain[i]*(g[i]+d.q[i]);
                for (int j=0; j<d.n; ++j) if (id[j]>=0)
                    c[id[i]][id[j]]+=gain[i]*gain[j]*d.p[i*d.n+j];
            }
        }
        if (!factor(c,n)) return false;
        inverse_transpose(c,n,w);
        std::fill_n(y,d.m,0.);
        if (nr) {
            // General active rows: project w onto Rw = b - A offset,
            // R=A Z B^{-1}. Refuse dependent or ill-conditioned faces.
            double z[max_n];
            for (int i=0; i<nr; ++i) {
                const Row& a=d.rows[residual[i]];
                std::fill_n(r[i],n,0.);
                for (int j=0; j<a.size; ++j) {
                    int v=a.col[j];
                    if (id[v]>=0) r[i][id[v]]+=gain[v]*a.val[j];
                }
                inverse_transpose(c,n,r[i]);
                z[i]=dot(r[i],w,n)-bound(residual[i])+a.dot(x);
                for (int j=0; j<=i; ++j) gram[i][j]=dot(r[i],r[j],n);
            }
            if (!factor(gram,nr)) return false;
            inverse_transpose(gram,nr,z);
            inverse(gram,nr,z);
            for (int i=0; i<nr; ++i) {
                if (!std::isfinite(z[i])) return false;
                y[residual[i]]=z[i];
                for (int j=0; j<n; ++j) w[j]-=z[i]*r[i][j];
            }
        }
        inverse(c,n,w);
        for (int j=0; j<d.n; ++j) if (id[j]>=0) x[j]+=gain[j]*w[id[j]];
        if (ne) {
            d.product(x,g);
            for (int j=0; j<d.n; ++j) g[j]+=d.q[j];
            for (int i=0; i<nr; ++i) d.rows[residual[i]].add(y[residual[i]],g);
            for (int i=ne-1; i>=0; --i) {
                const auto& s=history[i];
                double v=0.;
                for (int j=0; j<s.count; ++j) v-=s.gain[j]*g[s.var[j]];
                y[s.row]=v/s.pivot;
                d.rows[s.row].add(y[s.row],g);
            }
        }
        t.eliminated=ne; t.residual_rows=nr;
        return true;
    }

    bool iterate(const Problem& d, double* x, double* y, Trace& t) {
        while (t.proposals<24) {
            ++t.proposals;
            if (!fit(d,x,y,t)) return false;
            bool changed=false;
            // Price all rows together; add local maxima with disjoint
            // supports, rather than every incompatible guessed contact.
            double best[max_n]{};
            int owner[max_n], add[max_m]{};
            for (int i=0; i<d.m; ++i) {
                const auto& a=d.rows[i];
                if (face[i]) {
                    if (face[i]*y[i]<-1.e-9) { face[i]=0; changed=true; }
                    continue;
                }
                double v=a.dot(x), violation=std::max(v-d.u[i],d.l[i]-v);
                if (!(violation>1.e-9)) continue;
                add[i]=v>d.u[i] ? 1 : -1;
                double norm=0.;
                for (int j=0; j<a.size; ++j) norm+=std::abs(a.val[j]);
                double score=violation/norm;
                if (!(score>0. && std::isfinite(score))) return false;
                for (int j=0; j<a.size; ++j) {
                    int k=a.col[j];
                    if (score>best[k]) { best[k]=score; owner[k]=i; }
                }
            }
            for (int i=0; i<d.m; ++i) if (add[i]) {
                const auto& a=d.rows[i];
                bool take=true;
                for (int j=0; j<a.size; ++j) take &= owner[a.col[j]]==i;
                if (take) { face[i]=add[i]; changed=true; }
            }
            if (!changed) return true;
        }
        return false;
    }

public:
    // No witness use in the search. A false return invalidates both outputs.
    bool solve(const Problem& d, const double* center, double* x, double* y, Trace& t) {
        t={};
        if (iterate(d,x,y,t) && check(d,center,x,y)) return true;
        std::fill_n(face,max_m,0);
        return false;
    }
};

} // namespace network
