// Feasibility probe only, never called from qp.hpp. Trusted benchmark CSR ABI.
#include "qp.hpp"
#include <array>
#include <chrono>
using namespace xqp;
using Clock=std::chrono::steady_clock;
using Signs=std::vector<std::int8_t>;
using Bits=std::array<std::uint64_t,12>; // 768-column diagnostic limit
constexpr double shift=0x1p-24, weight=0x1p24;
struct Matrix {
    int rows;
    const int *ptr,*col;
    const double* val;
    Csr copy() const {
        int k=ptr[rows];
        return {{ptr,ptr+rows+1},{col,col+k},{val,val+k}};
    }
};
static double elapsed(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now()-start).count();
}

// Diagonal-free primal/dual trial. Only problem data enter here. Neither
// the true support nor any point from a reference solver is available.
static bool predict(const Csr& p,const Csr& a,const Vec& q,const Vec& l,const Vec& u,
                    Vec& x,Vec& y,Signs& w,std::int8_t* history) {
    int n=p.rows(), m=a.rows();
    Vec v(n),b(n);
    auto multiply=[&](bool gram) {
        if (!gram) p.symmetric_product(v,b);
        else {
            std::fill(b.begin(),b.end(),0.);
            for (int i=0;i<m;++i) a.add(i,a.dot(i,v),b);
        }
    };
    auto estimate=[&](bool gram) {
        for (int i=0;i<n;++i) v[i]=((i*137+17)%257-128)/128.;
        double lambda=0.;
        for (int k=0;k<8;++k) {
            multiply(gram);
            lambda=std::sqrt(std::inner_product(b.begin(),b.end(),b.begin(),0.));
            if (!(lambda>0.) || !std::isfinite(lambda)) return 0.;
            for (int i=0;i<n;++i) v[i]=b[i]/lambda;
        }
        return lambda;
    };
    const double lp=estimate(false), la=estimate(true);
    if (!(lp>0 && la>0)) return false;
    const double tau=.85/lp, eta=.40/(tau*la);
    for (int k=0;k<64;++k) {
        p.symmetric_product(x,b);
        for (int i=0;i<m;++i) {
            double z=a.dot(i,x)+y[i]/eta;
            double next=eta*(z-std::clamp(z,l[i],u[i]));
            a.add(i,2*next-y[i],b);
            y[i]=next;
            history[k*m+i]=w[i]=static_cast<std::int8_t>((next>0.)-(next<0.));
        }
        for (int j=0;j<n;++j) x[j]-=tau*(b[j]+q[j]);
    }
    return detail::norm(x)<1e8 && detail::norm(y)<1e8;
}

// Same blocked Cholesky arithmetic as the v16 Dense path, reproduced here
// to leave the library ABI and its private members unchanged.
struct Upper {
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

};

struct Normal {
    bool dense;
    int n;
    Vec h,buf;
    Ids perm;
    detail::Profile::Compact ldl;
    explicit Normal(int n_,bool d): dense(d),n(n_),buf(n),perm(n) {}
    bool build_dense(const Csr& p,const Csr& a,const Signs& w,double* stats) {
        h.assign(n*n,0.);
        for (int i=0;i<n;++i) {
            for (int k=p.ptr[i];k<p.ptr[i+1];++k) h[p.col[k]*n+i]=p.val[k];
            h[n*i+i]+=shift;
        }
        for (int i=0;i<a.rows();++i) if (w[i]) {
            std::fill(buf.begin(),buf.end(),0.);
            a.add(i,1.,buf);
            for (int j=0;j<n;++j) {
                double c=weight*buf[j];
                for (int k=j;k<n;++k) h[j*n+k]+=c*buf[k];
            }
        }
        stats[0]=stats[1]=n*(n+1)/2;
        return Upper::factor(h,n);
    }
    bool build_sparse(const Csr& p,const Csr& a,const Signs& w,double* stats) {
        std::vector<Bits> graph(n,Bits{});
        struct Entry {int i,j; double value;};
        std::vector<Entry> entries;
        entries.reserve(p.val.size()+6*a.rows());
        auto add=[&](int i,int j,double value) {
            entries.push_back({i,j,value});
            if (i==j) return;
            graph[i][j/64]|=std::uint64_t(1)<<(j%64);
            graph[j][i/64]|=std::uint64_t(1)<<(i%64);
        };
        for (int i=0;i<n;++i) {
            add(i,i,0.);
            for (int k=p.ptr[i];k<p.ptr[i+1];++k) add(i,p.col[k],p.val[k]);
        }
        for (int i=0;i<a.rows();++i) if (w[i]) {
            if (a.ptr[i+1]-a.ptr[i]>12) return false;
            for (int k=a.ptr[i];k<a.ptr[i+1];++k)
                for (int s=a.ptr[i];s<=k;++s)
                    add(a.col[k],a.col[s],weight*a.val[k]*a.val[s]);
        }
        int words=(n+63)/64;
        auto card=[&](int i) {
            int d=0;
            for (int j=0;j<words;++j) d+=std::popcount(graph[i][j]);
            return d;
        };
        Ids degree(n);
        for (int i=0;i<n;++i) degree[i]=card(i);
        // Greedy exact minimum degree, including all clique insertions.
        for (int step=0;step<n;++step) {
            int pivot=int(std::min_element(degree.begin(),degree.end())-degree.begin());
            perm[pivot]=step;
            degree[pivot]=n+1;
            const auto& neighbors=graph[pivot];
            for (int b=0;b<words;++b) {
                auto word=neighbors[b];
                while (word) {
                    int i=64*b+std::countr_zero(word);
                    word&=word-1;
                    for (int j=0;j<words;++j) graph[i][j]|=neighbors[j];
                    graph[i][pivot/64]&=~(std::uint64_t(1)<<(pivot%64));
                    graph[i][i/64]&=~(std::uint64_t(1)<<(i%64));
                    degree[i]=card(i);
                }
            }
        }
        for (auto& e:entries) {
            e.i=perm[e.i]; e.j=perm[e.j];
            if (e.i<e.j) std::swap(e.i,e.j);
        }
        std::sort(entries.begin(),entries.end(),[](const Entry& x,const Entry& y) {
            return x.i<y.i || (x.i==y.i && x.j<y.j);
        });
        Csr normal;
        normal.col.reserve(entries.size()); normal.val.reserve(entries.size());
        size_t pos=0;
        for (int i=0;i<n;++i) {
            while (pos<entries.size() && entries[pos].i==i) {
                int j=entries[pos].j;
                double v=0.;
                do { v+=entries[pos++].value; }
                while (pos<entries.size() && entries[pos].i==i && entries[pos].j==j);
                normal.col.push_back(j);
                normal.val.push_back(v);
            }
            normal.ptr.push_back(int(normal.val.size()));
        }
        Csr empty;
        Ids id(n);
        std::iota(id.begin(),id.end(),0);
        stats[0]=double(normal.val.size());
        if (!ldl.analyze(normal,empty,id,{},n,200000)) return false;
        stats[1]=double(ldl.val.size()+n);
        if (!ldl.factorize(normal,empty,id,buf,shift,{})) return false;
        return std::all_of(ldl.inv.begin(),ldl.inv.end(),[](double v){return v>0.;});
    }
    void solve(Vec& x) {
        if (dense) {
            Upper::forward(h,x.data(),n);
            Upper::backward(h,x,n);
        } else {
            for (int i=0;i<n;++i) buf[perm[i]]=x[i];
            ldl.apply(buf);
            for (int i=0;i<n;++i) x[i]=buf[perm[i]];
        }
    }
};

// Null label selects causal mode. The privileged mode reads signs only.
// Neither returns a production solver status. Both candidates are checked
// outside timing with independent exact arithmetic.
extern "C" int probe(Matrix pm,Matrix am,const double* q0,const double* l0,const double* u0,
                     const std::int8_t* label,int rounds,double* result_x,double* result_y,
                     std::int8_t* history,double* stats) noexcept {
    try {
        auto t=Clock::now();
        const int n=pm.rows,m=am.rows;
        if (n<=0 || n>768 || m<=0 || m>1536 || rounds<1 || rounds>2) return 1;
        Csr p=pm.copy(), a=am.copy();
        p.validate(n,true); a.validate(n,false);
        Vec q(q0,q0+n),l(l0,l0+m),u(u0,u0+m),x(n),y(m),dx(n),rp(m);
        if (!std::isfinite(detail::norm(q))) return 1;
        for (int i=0;i<m;++i) if (!std::isfinite(l[i]) || !std::isfinite(u[i]) || l[i]>=u[i]) return 1;
        Signs w(m);
        stats[0]=elapsed(t); t=Clock::now();
        if (label) std::copy(label,label+m,w.begin());
        else if (!predict(p,a,q,l,u,x,y,w,history)) return 2;
        stats[1]=elapsed(t); t=Clock::now();
        bool dense=p.val.size()>size_t(n)*n/4 || a.val.size()>size_t(m)*n/4;
        Normal factor(n,dense);
        bool ok=dense ? factor.build_dense(p,a,w,stats+4) : factor.build_sparse(p,a,w,stats+4);
        stats[2]=elapsed(t); t=Clock::now();
        if (!ok) return 3;
        for (int k=0;k<rounds;++k) {
            p.symmetric_product(x,dx);
            for (int j=0;j<n;++j) dx[j]=-dx[j]-q[j];
            for (int i=0;i<m;++i) if (w[i]) {
                rp[i]=a.dot(i,x)-(w[i]>0 ? u[i] : l[i]);
                a.add(i,-y[i]-weight*rp[i],dx);
            }
            factor.solve(dx);
            for (int j=0;j<n;++j) x[j]+=dx[j];
            for (int i=0;i<m;++i) if (w[i]) y[i]+=weight*(rp[i]+a.dot(i,dx));
        }
        stats[3]=elapsed(t);
        if (!std::isfinite(detail::norm(x)) || !std::isfinite(detail::norm(y))) return 4;
        std::copy(x.begin(),x.end(),result_x);
        std::copy(y.begin(),y.end(),result_y);
        return 0;
    } catch (...) { return 5; }
}
